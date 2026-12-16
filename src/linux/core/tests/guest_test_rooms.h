#pragma once

#include <cstdint>
#include <string>

#include "kannu/guest_room.h"

// The same guest room as a host and as a guest have it, from Python's values, as
// GuestRoomCryptoTests.swift has them, so that no test waits for 600000 rounds but the one that
// checks them.
namespace kannu::test {

inline GuestKey roomKey() {
    return *GuestKey::fromSecretHex(
        "b7e151628aed2a6abf7158809cf4f3c762e7160f38b4da56a784d9045190cfef");
}

inline const std::string roomId =
    "1114d4970a98625f56cadbbd83d41a5f7c4f9d4286bf41df2b1e243bce758f7d";

inline GuestRoom visitedRoom() {
    return {*GuestRoomCode::read("8nkyge6kca"), roomId,
            *guest_crypto::fromHex(
                "e32b4149dafa1381860ae67c4e3eccb62f9136e0da0c5bee65e8be7c4e6ee4e3"),
            std::nullopt};
}

inline GuestRoom hostedRoom() {
    GuestRoom room = visitedRoom();
    room.key = roomKey();
    return room;
}

// The room's id with another room's content key, as someone without the code has it.
inline GuestRoom elsewhereRoom() {
    return {*GuestRoomCode::read("f42snkvm9d"), roomId,
            *guest_crypto::fromHex(
                "80abe5397fe85298d4ec67fe4b94ffa39c311a0bdb05aa04e6a1b7a0623d94d7"),
            std::nullopt};
}

// The key made from a small number: 62 zeros and the number in hex.
inline GuestKey numberedKey(unsigned number) {
    static const char digits[] = "0123456789abcdef";
    std::string secret(62, '0');
    secret += digits[(number >> 4) & 15];
    secret += digits[number & 15];
    return *GuestKey::fromSecretHex(secret);
}

// Seconds since 1970.
inline constexpr std::int64_t guestNow = 1'800'000'000;

}  // namespace kannu::test
