#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <marmot.h>

#include "kannu/kannu_client.h"

namespace kannu::test {

// Marmot C on a storage KannuClient made, for what Kannu itself never does: making another
// member an admin, and signing out without deleting.
class MarmotCClient {
public:
    MarmotCClient(const Configuration& configuration, std::shared_ptr<SecretStore> secretStore) {
        MarmotDeployment* deployment = nullptr;
        check(marmot_deployment_neutral(&deployment));
        check(marmot_deployment_set_keychain_service(deployment,
                                                     configuration.keychainService.c_str()));
        MarmotSecretStore store{};
        store.user_data = new std::shared_ptr<SecretStore>(std::move(secretStore));
        store.has_secret_for_label = [](void* data, const char* label, std::uint8_t* present) {
            *present = at(data).hasSecretForLabel(label);
            return std::uint32_t(MARMOT_SECRET_STORE_STATUS_OK);
        };
        store.has_secret_for_account_id = [](void* data, const char* id, std::uint8_t* present) {
            *present = at(data).hasSecretForAccountId(id);
            return std::uint32_t(MARMOT_SECRET_STORE_STATUS_OK);
        };
        store.write_secret = [](void* data, const char* label, const char* id, const char* key) {
            at(data).writeSecret(label, id, key);
            return std::uint32_t(MARMOT_SECRET_STORE_STATUS_OK);
        };
        store.load_secret = [](void* data, const char* label, const char* id, char** key) {
            const auto loaded = at(data).loadSecret(label, id);
            if (!loaded) return std::uint32_t(MARMOT_SECRET_STORE_STATUS_NOT_FOUND);
            *key = static_cast<char*>(std::malloc(loaded->size() + 1));
            std::memcpy(*key, loaded->c_str(), loaded->size() + 1);
            return std::uint32_t(MARMOT_SECRET_STORE_STATUS_OK);
        };
        store.remove_secret = [](void* data, const char* label, const char* id) {
            at(data).removeSecret(label, id);
            return std::uint32_t(MARMOT_SECRET_STORE_STATUS_OK);
        };
        store.free_secret = [](void*, char* key) { std::free(key); };
        store.destroy = [](void* data) { delete static_cast<std::shared_ptr<SecretStore>*>(data); };

        MarmotClientOptions options{};
        options.store = &store;
        options.disable_public_avatar_acquisition = 1;
        options.relay_policy = configuration.allowsLoopbackRelays
                                   ? MARMOT_RELAY_POLICY_ALLOW_LOOPBACK
                                   : MARMOT_RELAY_POLICY_PUBLIC_ONLY;
        std::vector<const char*> relays;
        for (const auto& relay : configuration.relays) relays.push_back(relay.c_str());
        const auto status = marmot_client_new_with_configuration(
            configuration.rootPath.c_str(), relays.data(), relays.size(), &options, deployment,
            &client_);
        marmot_deployment_free(deployment);
        check(status);
    }
    ~MarmotCClient() {
        marmot_client_shutdown_and_close(client_);
        marmot_client_free(client_);
    }
    MarmotCClient(const MarmotCClient&) = delete;
    MarmotCClient& operator=(const MarmotCClient&) = delete;

    MarmotClient* get() const { return client_; }

    static void check(MarmotStatus status) {
        if (status == MARMOT_STATUS_OK) return;
        char* message = marmot_last_error_message();
        const std::string text = message ? message : "";
        marmot_string_free(message);
        throw std::runtime_error("Marmot C status " + std::to_string(int(status)) + ": " + text);
    }

private:
    static SecretStore& at(void* data) { return **static_cast<std::shared_ptr<SecretStore>*>(data); }

    MarmotClient* client_ = nullptr;
};

}  // namespace kannu::test
