// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "OnlineLibrary.h"
#include "Effects.h"

#include <random>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#pragma comment (lib, "crypt32.lib")

namespace
{
    constexpr const char* keyProp = "bibliothequeCle";
    constexpr const char* authorProp = "bibliothequePseudo";
    constexpr int timeoutMs = 15000;
    constexpr int maxBody = 300 * 1024;             // la même limite que le serveur
    constexpr int maxAnswer = 2 * 1024 * 1024;

    /** Chiffrement de Windows, lié au compte de l'utilisateur : copié ailleurs, le fichier de réglages ne donne pas la clé. */
    juce::MemoryBlock protect (const juce::MemoryBlock& data, bool encrypt)
    {
        DATA_BLOB in { (DWORD) data.getSize(), (BYTE*) data.getData() }, out {};
        const auto ok = encrypt ? CryptProtectData (&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
                                : CryptUnprotectData (&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
        juce::MemoryBlock result;

        if (ok)
        {
            result.append (out.pbData, out.cbData);
            LocalFree (out.pbData);
        }

        return result;
    }

    OnlinePreset readPreset (const juce::var& json)
    {
        OnlinePreset p;
        p.id = json["id"].toString();
        p.name = json["name"].toString();
        p.author = json["author"].toString();
        p.description = json["description"].toString();
        p.category = json["category"].toString();
        p.downloads = json["downloads"];
        p.hidden = json["hidden"];

        if (auto kinds = json["kinds"].getArray())
        {
            for (auto& kind : *kinds)
            {
                const auto text = kind.toString();

                if (text.startsWith ("vst3:"))
                    p.plugins.add (text.fromFirstOccurrenceOf (":", false, false));

                const auto known = findEffectType (text);
                p.effects.add (text.startsWith ("vst3:") ? p.plugins[p.plugins.size() - 1] : known != nullptr ? known->name : U ("effet inconnu"));
            }
        }

        return p;
    }

    OnlineLibrary::Page readPage (const juce::var& json)
    {
        OnlineLibrary::Page page;
        page.more = json["more"];

        if (auto list = json["presets"].getArray())
            for (auto& p : *list)
                page.presets.push_back (readPreset (p));

        return page;
    }
}

//==============================================================================
OnlineLibrary::OnlineLibrary (juce::PropertiesFile& p)
    : address (juce::SystemStats::getEnvironmentVariable ("STUDIO_BIBLIOTHEQUE", STUDIO_LIBRARY_URL)), settings (p)
{
}

OnlineLibrary::~OnlineLibrary()
{
    {
        const juce::ScopedLock sl (streamLock);
        closing = true;

        for (auto s : streams)
            s->cancel();
    }

    threads.removeAllJobs (true, timeoutMs + 5000);
}

const std::vector<OnlineLibrary::Category>& OnlineLibrary::getCategories()
{
    static const std::vector<Category> list { { "rap", "Rap" }, { "chant", "Chant" }, { "parole", "Voix parlée" },
                                              { "instrument", "Instrument" }, { "special", "Effet spécial" } };
    return list;
}

//==============================================================================
void OnlineLibrary::send (const juce::String& method, const juce::URL& url, const juce::String& body, const juce::String& key,
                          std::function<void (juce::Result, juce::var)> done)
{
    // La clé ne voyage que chiffrée, sauf vers ce PC pendant les essais.
    if (! address.startsWith ("https://") && ! address.startsWith ("http://127.0.0.1:"))
        return juce::MessageManager::callAsync ([done] { done (juce::Result::fail (U ("La bibliothèque en ligne n'est pas encore ouverte.")), {}); }), void();

    threads.addJob ([this, method, url = body.isEmpty() ? url : url.withPOSTData (body), key, done, self = juce::WeakReference<OnlineLibrary> (this)]
    {
        juce::WebInputStream stream (url, false);
        stream.withCustomRequestCommand (method).withConnectionTimeout (timeoutMs).withNumRedirectsToFollow (0)
              .withExtraHeaders ("Content-Type: application/json\r\n" + (key.isEmpty() ? juce::String() : "Authorization: Bearer " + key + "\r\n"));

        {
            const juce::ScopedLock sl (streamLock);

            if (closing)
                return;

            streams.add (&stream);
        }

        juce::MemoryOutputStream answer;
        const bool reached = stream.connect (nullptr);

        if (reached)
        {
            char buffer[8192];

            for (int n; answer.getDataSize() <= (size_t) maxAnswer && (n = stream.read (buffer, sizeof (buffer))) > 0;)
                answer.write (buffer, (size_t) n);
        }

        {
            const juce::ScopedLock sl (streamLock);
            streams.removeFirstMatchingValue (&stream);

            if (closing)
                return;
        }

        const auto status = stream.getStatusCode();
        auto result = juce::Result::ok();
        juce::var json;

        if (! reached || status == 0)
            result = juce::Result::fail (U ("Impossible de joindre la bibliothèque. Vérifie ta connexion internet."));
        else if (answer.getDataSize() > (size_t) maxAnswer || PresetLibrary::parse (answer.toUTF8(), json).failed() || ! json.isObject())
            result = juce::Result::fail (U ("La bibliothèque a donné une réponse illisible. Réessaie plus tard."));
        else if (status < 200 || status > 299)
            result = juce::Result::fail (json["error"].isString() ? json["error"].toString().substring (0, 200)
                                                                  : U ("La bibliothèque a un problème. Réessaie plus tard."));

        juce::MessageManager::callAsync ([self, done, result, json]
        {
            if (self != nullptr)
                done (result, json);
        });
    });
}

//==============================================================================
void OnlineLibrary::search (const juce::String& words, const juce::String& category, bool recentFirst, int page, std::function<void (juce::Result, Page)> done)
{
    send ("GET", juce::URL (address + "/v1/presets").withParameter ("q", words.substring (0, 60)).withParameter ("category", category)
                     .withParameter ("sort", recentFirst ? "recent" : "popular").withParameter ("page", juce::String (page)),
          {}, {}, [done] (juce::Result r, juce::var json) { done (r, readPage (json)); });
}

void OnlineLibrary::getMine (std::function<void (juce::Result, Page)> done)
{
    // Sans clé, rien n'a été publié depuis ce PC : inutile de déranger le serveur.
    if (getKey().isEmpty())
        return juce::MessageManager::callAsync ([done] { done (juce::Result::ok(), {}); }), void();

    send ("GET", juce::URL (address + "/v1/mine"), {}, getKey(), [done] (juce::Result r, juce::var json) { done (r, readPage (json)); });
}

void OnlineLibrary::download (const juce::String& id, std::function<void (juce::Result, Preset)> done)
{
    send ("GET", juce::URL (address + "/v1/presets/" + id), {}, {}, [done] (juce::Result r, juce::var json)
    {
        Preset preset;

        if (r.wasOk())
            r = PresetLibrary::check (json["preset"], preset);

        done (r, preset);
    });
}

void OnlineLibrary::publish (const Preset& preset, const juce::String& author, const juce::String& category, std::function<void (juce::Result, juce::String)> done)
{
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("name", preset.name.trim());
    root->setProperty ("author", author.trim());
    root->setProperty ("description", preset.description.trim());
    root->setProperty ("category", category);
    root->setProperty ("effects", preset.effects);
    const auto body = juce::JSON::toString (juce::var (root.release()), true);

    auto ready = body.getNumBytesAsUTF8() > (size_t) maxBody
                    ? juce::Result::fail (U ("Les réglages de ces effets prennent trop de place pour être partagés en ligne."))
                    : getKey().isEmpty() ? createKey() : juce::Result::ok();

    if (ready.failed())
        return juce::MessageManager::callAsync ([done, ready] { done (ready, {}); }), void();

    send ("POST", juce::URL (address + "/v1/presets"), body, getKey(), [this, done, author] (juce::Result r, juce::var json)
    {
        if (r.wasOk())
            settings.setValue (authorProp, author.trim());

        done (r, json["hidden"] ? U ("Preset mis à jour, mais il reste masqué : il a été signalé et doit être vérifié.")
                                : json["updated"] ? U ("Ton preset en ligne est à jour.") : U ("Ton preset est en ligne. Merci !"));
    });
}

void OnlineLibrary::remove (const juce::String& id, std::function<void (juce::Result)> done)
{
    send ("DELETE", juce::URL (address + "/v1/presets/" + id), {}, getKey(), [done] (juce::Result r, juce::var) { done (r); });
}

void OnlineLibrary::report (const juce::String& id, const juce::String& reason, std::function<void (juce::Result)> done)
{
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("reason", reason);
    send ("POST", juce::URL (address + "/v1/presets/" + id + "/report"), juce::JSON::toString (juce::var (root.release()), true), {},
          [done] (juce::Result r, juce::var) { done (r); });
}

//==============================================================================
juce::String OnlineLibrary::getKey() const
{
    juce::MemoryOutputStream stored;

    if (const auto text = settings.getValue (keyProp); text.isEmpty() || ! juce::Base64::convertFromBase64 (stored, text))
        return {};

    const auto key = protect (stored.getMemoryBlock(), false);
    return key.getSize() == 32 ? juce::String::toHexString (key.getData(), (int) key.getSize(), 0) : juce::String();
}

juce::Result OnlineLibrary::createKey()
{
    std::random_device source;          // le générateur sûr de Windows, contrairement à juce::Random
    juce::MemoryBlock key;

    for (int i = 0; i < 8; ++i)
    {
        const auto part = (juce::uint32) source();
        key.append (&part, sizeof (part));
    }

    const auto stored = protect (key, true);
    settings.setValue (keyProp, juce::Base64::toBase64 (stored.getData(), stored.getSize()));

    // Une clé perdue, et le preset ne pourrait plus être supprimé : on ne publie que si elle est bien rangée.
    if (stored.isEmpty() || ! settings.save() || getKey().isEmpty())
        return juce::Result::fail (U ("Impossible d'enregistrer ta clé sur ce PC. Rien n'a été publié."));

    return juce::Result::ok();
}
