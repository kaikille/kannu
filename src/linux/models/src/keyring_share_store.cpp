#include <libsecret/secret.h>

#include "kannu/models/keyring_share_store.h"

#include <memory>

#include "kannu/models.h"

namespace kannu::models {

namespace {

const SecretSchema* schema() {
    static const SecretSchema made = [] {
        SecretSchema schema{};
        schema.name = "app.kannu.LocationShares";
        schema.flags = SECRET_SCHEMA_NONE;
        schema.attributes[0] = {"service", SECRET_SCHEMA_ATTRIBUTE_STRING};
        schema.attributes[1] = {"account", SECRET_SCHEMA_ATTRIBUTE_STRING};
        return schema;
    }();
    return &made;
}

void check(GError* error) {
    if (!error) return;
    const std::unique_ptr<GError, void (*)(GError*)> owned(error, g_error_free);
    throw Error(Error::Code::other, std::string("the keyring failed: ") + error->message);
}

}  // namespace

std::vector<OwnLocationShare> KeyringShareStore::load(const std::string& accountId) {
    GError* error = nullptr;
    const std::unique_ptr<gchar, void (*)(gchar*)> kept(
        secret_password_lookup_sync(schema(), nullptr, &error, "service", service_.c_str(),
                                    "account", accountId.c_str(), nullptr),
        secret_password_free);
    check(error);
    return kept ? OwnLocationShare::fromJson(kept.get()) : std::vector<OwnLocationShare>();
}

void KeyringShareStore::save(const std::string& accountId,
                             const std::vector<OwnLocationShare>& shares) {
    GError* error = nullptr;
    if (shares.empty())
        secret_password_clear_sync(schema(), nullptr, &error, "service", service_.c_str(),
                                   "account", accountId.c_str(), nullptr);
    else
        secret_password_store_sync(schema(), SECRET_COLLECTION_DEFAULT, "Kannu location sharing",
                                   OwnLocationShare::json(shares).c_str(), nullptr, &error,
                                   "service", service_.c_str(), "account", accountId.c_str(),
                                   nullptr);
    check(error);
}

}  // namespace kannu::models
