#include "kannu/win/credential_share_store.h"

#include <windows.h>
#include <wincred.h>

#include <memory>
#include <set>

#include "kannu/models.h"
#include "wide.h"

namespace kannu::win {

namespace {

[[noreturn]] void refuse(DWORD error) {
    throw Error(Error::Code::other,
                "Windows' Credential Manager failed with error " + std::to_string(error));
}

std::wstring beginning(const std::string& accountId) {
    return wide("location-share." + accountId + ".");
}

std::wstring ending(const std::string& service) { return wide("." + service); }

// Calls body with each entry of the account under the service.
template <typename Body>
void forEach(const std::string& accountId, const std::string& service, Body body) {
    DWORD count = 0;
    CREDENTIALW** found = nullptr;
    if (!CredEnumerateW((beginning(accountId) + L"*").c_str(), 0, &count, &found)) {
        if (const DWORD error = GetLastError(); error != ERROR_NOT_FOUND) refuse(error);
        return;
    }
    const std::unique_ptr<CREDENTIALW*, void (*)(void*)> owned(
        found, [](void* entries) { CredFree(entries); });
    const auto last = ending(service);
    for (DWORD i = 0; i < count; ++i)
        // A share's id has no dot, so this is no entry of a service whose name ends in this one's.
        if (const std::wstring name = found[i]->TargetName;
            name.ends_with(last) && name.find(L'.', beginning(accountId).size()) ==
                                        name.size() - last.size())
            body(*found[i]);
}

}  // namespace

std::vector<OwnLocationShare> CredentialShareStore::load(const std::string& accountId) {
    std::vector<OwnLocationShare> shares;
    forEach(accountId, service_, [&](const CREDENTIALW& entry) {
        const std::string kept(reinterpret_cast<const char*>(entry.CredentialBlob),
                               entry.CredentialBlobSize);
        for (auto& share : OwnLocationShare::fromJson(kept)) shares.push_back(std::move(share));
    });
    return shares;
}

void CredentialShareStore::save(const std::string& accountId,
                                const std::vector<OwnLocationShare>& shares) {
    std::set<std::wstring> gone;
    forEach(accountId, service_, [&](const CREDENTIALW& entry) { gone.insert(entry.TargetName); });
    for (const auto& share : shares) {
        std::wstring name = beginning(accountId) + wide(share.share) + ending(service_);
        std::string kept = OwnLocationShare::json({share});
        std::wstring comment = L"Kannu location sharing";
        CREDENTIALW entry{};
        entry.Type = CRED_TYPE_GENERIC;
        entry.TargetName = name.data();
        entry.Comment = comment.data();
        entry.CredentialBlobSize = static_cast<DWORD>(kept.size());
        entry.CredentialBlob = reinterpret_cast<BYTE*>(kept.data());
        // On this PC alone, where the other choice takes it along to a company's other PCs.
        entry.Persist = CRED_PERSIST_LOCAL_MACHINE;
        if (!CredWriteW(&entry, 0)) refuse(GetLastError());
        gone.erase(name);
    }
    for (const auto& name : gone)
        if (!CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0))
            if (const DWORD error = GetLastError(); error != ERROR_NOT_FOUND) refuse(error);
}

}  // namespace kannu::win
