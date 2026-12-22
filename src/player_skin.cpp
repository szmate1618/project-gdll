#include "player_model.hpp"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <zstd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace viewer {
namespace {
constexpr int vertices = 650, indices = 3888, stride = 20;
constexpr int payloadSize = vertices * stride + indices * 2;
constexpr unsigned char header[] = "GDRIG001";
constexpr int headerSize = sizeof(header) - 1, nonceSize = 12, tagSize = 16;

template<std::size_t N>
std::array<unsigned char, N> readExact(const std::filesystem::path& path) {
    std::array<unsigned char, N> bytes;
    std::ifstream input(path, std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), N) || input.peek() != EOF)
        throw std::runtime_error("Missing or invalid player rig or key");
    return bytes;
}

std::vector<unsigned char> decrypt(const std::filesystem::path& model, const std::filesystem::path& keyPath) {
    auto file = readExact<headerSize + nonceSize + payloadSize + tagSize>(model);
    if (std::memcmp(file.data(), header, headerSize)) throw std::runtime_error("Unknown player rig format");
    auto* nonce = file.data() + headerSize;
    auto* encrypted = nonce + nonceSize;
    std::vector<unsigned char> bytes(payloadSize + EVP_MAX_BLOCK_LENGTH);
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    auto key = readExact<32>(keyPath);
    const bool ready = ctx && EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, key.data(), nonce) == 1;
    OPENSSL_cleanse(key.data(), key.size());
    int size = 0, tail = 0;
    if (!ready || EVP_DecryptUpdate(ctx.get(), nullptr, &size, header, headerSize) != 1 ||
        EVP_DecryptUpdate(ctx.get(), bytes.data(), &size, encrypted, payloadSize) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, tagSize, encrypted + payloadSize) != 1 ||
        EVP_DecryptFinal_ex(ctx.get(), bytes.data() + size, &tail) != 1 || size + tail != payloadSize)
        throw std::runtime_error("Player rig authentication failed");
    return bytes;
}
std::vector<PlayerSkinVertex> decode(const std::vector<unsigned char>& bytes) {
    std::vector<PlayerSkinVertex> mesh(vertices);
    for (int i = 0; i < vertices; ++i) {
        const auto* p = bytes.data() + stride * i;
        auto& v = mesh[i];
        v.controlPoint = static_cast<unsigned short>(i);
        // Little-endian float32 XYZ, four joint IDs and four integer percentages.
        static_assert(sizeof(float) == 4);
        std::memcpy(&v.position.x, p, 12);
        if (!(glm::length(v.position) <= 2.f)) throw std::runtime_error("Invalid player vertex");
        int total = 0;
        for (int j = 0; j < 4; ++j) {
            const auto bone = p[12 + j], weight = p[16 + j];
            if (bone >= std::tuple_size_v<PlayerPalette> || (weight && !bone))
                throw std::runtime_error("Invalid player joint");
            total += weight;
            v.joints[j] = bone;
            v.weights[j] = weight * .01f;
        }
        if (total != 100) throw std::runtime_error("Invalid player skin weights");
    }
    std::vector<PlayerSkinVertex> triangles;
    triangles.reserve(indices);
    const auto* index = bytes.data() + vertices * stride;
    for (int i = 0; i < indices; ++i, index += 2)
        triangles.push_back(mesh.at(index[0] | (index[1] << 8)));
    return triangles;
}

std::vector<PlayerSkinVertex> builtInPlayerSkin() {
    static constexpr unsigned char packed[] = {
#include "player_mesh.inc"
    };
    std::vector<unsigned char> planes(payloadSize), bytes(payloadSize);
    if (ZSTD_decompress(planes.data(), planes.size(), packed, sizeof(packed)) != planes.size())
        throw std::runtime_error("Invalid built-in player mesh");
    // Undo prepare.py's byte planes before applying the same topology,
    // joint and weight checks used for a local model.
    constexpr int split = vertices * stride;
    for (int i = 0; i < split; ++i) bytes[i] = planes[(i % stride) * vertices + i / stride];
    for (int i = 0; i < 2 * indices; ++i) bytes[split + i] = planes[split + (i % 2) * indices + i / 2];
    return decode(bytes);
}
} // namespace

std::vector<PlayerSkinVertex> loadPlayerSkin(const std::filesystem::path& model, const std::filesystem::path& key) {
    return decode(decrypt(model, key));
}

std::vector<PlayerSkinVertex> playerModel(const std::filesystem::path& model,
                                         const std::filesystem::path& defaultKey) {
    try {
        if (std::filesystem::exists(model)) {
            const auto* key = std::getenv("GD_PLAYER_RIG_KEY");
            if (key && *key) return loadPlayerSkin(model, std::filesystem::u8path(key));
            if (!defaultKey.empty()) return loadPlayerSkin(model, defaultKey);
        }
    } catch (const std::exception& e) {
        std::cerr << "Using the built-in player model. " << e.what() << '\n';
    }
    return builtInPlayerSkin();
}
} // namespace viewer
