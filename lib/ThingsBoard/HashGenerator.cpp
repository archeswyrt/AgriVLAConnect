// Header include.
#include "HashGenerator.h"

#if THINGSBOARD_ENABLE_OTA

// Library includes.
#include <sstream>
#include <iomanip>

HashGenerator::HashGenerator() :
    m_ctx(),
    m_hash_size(0)
{
    mbedtls_md_init(&m_ctx);
}

HashGenerator::~HashGenerator(void) {
    // Ensures to clean up the mbedtls memory after it has been used
    mbedtls_md_free(&m_ctx);
}

void HashGenerator::start(const mbedtls_md_type_t& type) {
    mbedtls_md_free(&m_ctx);
    m_hash_size = 0;

    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(type);
    if (info == nullptr) {
        return;
    }
    if (mbedtls_md_setup(&m_ctx, info, 0) != 0 || mbedtls_md_starts(&m_ctx) != 0) {
        mbedtls_md_free(&m_ctx);
        return;
    }

    m_hash_size = mbedtls_md_get_size(info);
}

bool HashGenerator::update(const uint8_t* data, const size_t& len) {
    return m_hash_size != 0 && mbedtls_md_update(&m_ctx, data, len) == 0;
}

std::string HashGenerator::get_hash_string() {
    // Calculate the current hash value
    uint8_t hash[MBEDTLS_MD_MAX_SIZE];
    if (m_hash_size == 0 || mbedtls_md_finish(&m_ctx, hash) != 0) {
        return {};
    }

    // Convert the hash value to a string
    std::stringstream ss;
    for (size_t i = 0; i < m_hash_size; i++) {
        ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(hash[i]);
    }
    return ss.str();
}

#endif // THINGSBOARD_ENABLE_OTA
