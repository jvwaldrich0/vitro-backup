// SPDX-License-Identifier: GPL-3.0-or-later
#include "vault.h"

#undef signals
#include <libsecret/secret.h>

using namespace Qt::StringLiterals;

namespace
{
const SecretSchema Schema{APP_ID, SECRET_SCHEMA_NONE, {{"backup", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}}, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};

struct Free {
    void operator()(gpointer object) const { g_object_unref(object); }
};
using Service = std::unique_ptr<SecretService, Free>;

Vault::Answer trouble(const char *what, GError *error)
{
    Vault::Answer out{nullptr, QString::fromLatin1(what), error ? QString::fromUtf8(error->message) : QString()};
    g_clear_error(&error);
    return out;
}
Service wallet(GError **error) // the shared one of libsecret would stay with a wallet program that ended meanwhile
{
    secret_service_disconnect();
    return Service(secret_service_get_sync(SECRET_SERVICE_OPEN_SESSION, nullptr, error));
}
// The wallet that new passwords go to. Without one, or a closed one, nothing can be said about what is in it
bool closed(SecretService *service)
{
    SecretCollection *usual = secret_collection_for_alias_sync(service, SECRET_COLLECTION_DEFAULT, SECRET_COLLECTION_NONE, nullptr, nullptr);
    const bool locked = usual && secret_collection_get_locked(usual);
    g_clear_object(&usual);
    return locked;
}
}

Vault::Answer Vault::read(const QString &id, bool ask)
{
    GError *error = nullptr;
    const Service service = wallet(&error);
    if (!service)
        return trouble("walletMissing", error);
    if (ask && closed(service.get())) {
        SecretCollection *usual = secret_collection_for_alias_sync(service.get(), SECRET_COLLECTION_DEFAULT, SECRET_COLLECTION_NONE, nullptr, nullptr);
        GList one{usual, nullptr, nullptr};
        secret_service_unlock_sync(service.get(), &one, nullptr, nullptr, nullptr);
        g_clear_object(&usual);
    }
    const std::unique_ptr<GHashTable, void (*)(GHashTable *)> about(secret_attributes_build(&Schema, "backup", id.toUtf8().constData(), nullptr), g_hash_table_unref);
    GList *items = secret_service_search_sync(service.get(), &Schema, about.get(), SecretSearchFlags(SECRET_SEARCH_ALL | (ask ? SECRET_SEARCH_UNLOCK : 0)), nullptr, &error);
    if (error)
        return trouble("walletMissing", error);
    Answer out;
    bool locked = false;
    for (GList *i = items; i && !out.password; i = i->next) {
        auto *item = SECRET_ITEM(i->data);
        if (secret_item_get_locked(item)) {
            locked = true;
            continue;
        }
        if (!secret_item_load_secret_sync(item, nullptr, nullptr))
            continue;
        if (SecretValue *value = secret_item_get_secret(item)) {
            gsize size = 0;
            const gchar *data = secret_value_get(value, &size);
            if (size > 0)
                out.password = std::make_shared<const Secret>(QByteArray(data, qsizetype(size)));
            secret_value_unref(value);
        }
    }
    g_list_free_full(items, g_object_unref);
    if (!out.password)
        out.problem = locked || closed(service.get()) ? u"walletLocked"_s : u"noPassword"_s;
    return out;
}

Vault::Answer Vault::write(const QString &id, const QString &label, const Password &password)
{
    GError *error = nullptr;
    const Service service = wallet(&error);
    if (!service)
        return trouble("walletMissing", error);
    SecretValue *value = secret_value_new(password->data(), gssize(password->size()), "text/plain");
    const std::unique_ptr<GHashTable, void (*)(GHashTable *)> about(secret_attributes_build(&Schema, "backup", id.toUtf8().constData(), nullptr), g_hash_table_unref);
    const bool ok = secret_service_store_sync(service.get(), &Schema, about.get(), SECRET_COLLECTION_DEFAULT, label.toUtf8().constData(), value, nullptr, &error);
    secret_value_unref(value);
    if (!ok)
        return trouble("walletLocked", error);
    Answer again = read(id, false); // it is really there
    if (again.password && (again.password->size() != password->size() || memcmp(again.password->data(), password->data(), password->size()) != 0))
        return {nullptr, u"walletMissing"_s, {}};
    return again;
}

void Vault::remove(const QString &id)
{
    GError *error = nullptr;
    secret_password_clear_sync(&Schema, nullptr, &error, "backup", id.toUtf8().constData(), nullptr);
    g_clear_error(&error);
}
