// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspTls.h"

#include "TlsRoots.h"

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <pspctrl.h>
#include <pspkernel.h>
#include <psprtc.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace psp {

namespace {

void log(const char* what, int error)
{
    char reason[128] = "";
    mbedtls_strerror(error, reason, sizeof(reason));
    char line[200];
    std::snprintf(line, sizeof(line), "PspTls: %s (-0x%04x %s)\n", what,
                  static_cast<unsigned>(-error), reason);
    platform::system().log(line);
}

// When this was built, as a date (20261213), less a day (time zones).
int buildDate()
{
    static const char kMonths[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char* built = __DATE__; // "Dec 13 2026"
    const char month[4] = {built[0], built[1], built[2], 0};
    const int at = static_cast<int>(std::strstr(kMonths, month) - kMonths) / 3 + 1;
    return std::atoi(built + 7) * 10000 + at * 100 + std::atoi(built + 4) - 1;
}

// Today: the console's clock; but a PSP whose battery ran flat has forgotten
// the date (it says 2011, or 1970), and one before this was built cannot be
// right: the build's then.
int today()
{
    ScePspDateTime now{};
    int date = 0;
    if (sceRtcGetCurrentClock(&now, 0) >= 0)
        date = now.year * 10000 + now.month * 100 + now.day;
    return std::max(date, buildDate());
}

int dateOf(const mbedtls_x509_time& t)
{
    return t.year * 10000 + t.mon * 100 + t.day;
}

// Each certificate's dates held against today() (mbedTLS asks the C
// library's clock, 1970 where the console's is lost). A clock set back to
// the build's date may find one "not valid yet" that is: let pass then.
// Who signed it and for which name is mbedTLS's, untouched.
int checkDates(void* /*unused*/, mbedtls_x509_crt* certificate, int /*depth*/, uint32_t* flags)
{
    *flags &= ~static_cast<uint32_t>(MBEDTLS_X509_BADCERT_FUTURE | MBEDTLS_X509_BADCERT_EXPIRED);
    const int date = today();
    if (dateOf(certificate->valid_to) < date)
        *flags |= MBEDTLS_X509_BADCERT_EXPIRED;
    if (dateOf(certificate->valid_from) > date && date > buildDate())
        *flags |= MBEDTLS_X509_BADCERT_FUTURE;
    return 0;
}

// More for the random numbers than the C library's source gives: the time to
// the microsecond, the stick's jitter, how the threads were run.
int moreEntropy(void* /*unused*/, unsigned char* out, std::size_t size, std::size_t* got)
{
    struct
    {
        u64 tick;
        SceInt64 system;
        SceCtrlData pad;
        SceKernelThreadInfo thread;
    } s{};
    sceRtcGetCurrentTick(&s.tick);
    s.system = sceKernelGetSystemTimeWide();
    sceCtrlPeekBufferPositive(&s.pad, 1);
    s.thread.size = sizeof(s.thread);
    sceKernelReferThreadStatus(sceKernelGetThreadId(), &s.thread);
    std::memset(out, 0, size);
    const auto* from = reinterpret_cast<const unsigned char*>(&s);
    for (std::size_t i = 0; i < sizeof(s); ++i)
        out[i % size] = static_cast<unsigned char>(out[i % size] * 31 + from[i]);
    *got = size;
    return 0;
}

// What every secure connection shares, while there is one.
struct Shared
{
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context random;
    mbedtls_x509_crt roots;
    mbedtls_ssl_config config;
    bool ok = false;

    Shared()
    {
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&random);
        mbedtls_x509_crt_init(&roots);
        mbedtls_ssl_config_init(&config);
        mbedtls_entropy_add_source(&entropy, moreEntropy, nullptr, 16, MBEDTLS_ENTROPY_SOURCE_WEAK);
        int error = mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, nullptr, 0);
        if (error == 0)
            error =
                mbedtls_x509_crt_parse(&roots, reinterpret_cast<const unsigned char*>(kTlsRoots),
                                       sizeof(kTlsRoots)); // (its end too: PEM)
        if (error == 0)
            error = mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT,
                                                MBEDTLS_SSL_TRANSPORT_STREAM,
                                                MBEDTLS_SSL_PRESET_DEFAULT);
        if (error != 0) {
            log("no secure connections", error);
            return;
        }
        mbedtls_ssl_conf_min_version(&config, MBEDTLS_SSL_MAJOR_VERSION_3,
                                     MBEDTLS_SSL_MINOR_VERSION_3); // TLS 1.2
        mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&config, &roots, nullptr);
        mbedtls_ssl_conf_verify(&config, checkDates, nullptr);
        mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random);
        ok = true;
    }
    ~Shared()
    {
        mbedtls_ssl_config_free(&config);
        mbedtls_x509_crt_free(&roots);
        mbedtls_ctr_drbg_free(&random);
        mbedtls_entropy_free(&entropy);
    }
    Shared(const Shared&) = delete;
    Shared& operator=(const Shared&) = delete;
};

std::shared_ptr<Shared> shared()
{
    static std::weak_ptr<Shared> kept;
    std::shared_ptr<Shared> now = kept.lock();
    if (!now) {
        now = std::make_shared<Shared>();
        kept = now;
    }
    return now;
}

class TlsSocket final : public platform::StreamSocket
{
public:
    explicit TlsSocket(std::unique_ptr<platform::StreamSocket> inner)
        : shared_(shared()), inner_(std::move(inner))
    {
        mbedtls_ssl_init(&ssl_);
    }
    ~TlsSocket() override
    {
        if (open_)
            mbedtls_ssl_close_notify(&ssl_);
        mbedtls_ssl_free(&ssl_);
    }
    TlsSocket(const TlsSocket&) = delete;
    TlsSocket& operator=(const TlsSocket&) = delete;

    bool setUp(const std::string& host)
    {
        if (!shared_->ok)
            return false;
        int error = mbedtls_ssl_setup(&ssl_, &shared_->config);
        if (error == 0)
            error = mbedtls_ssl_set_hostname(&ssl_, host.c_str());
        if (error != 0) {
            log("not set up", error);
            return false;
        }
        mbedtls_ssl_set_bio(&ssl_, this, sendInner, receiveInner, nullptr);
        return true;
    }

    int receive(void* data, std::size_t capacity) override
    {
        if (!greet())
            return failed_ ? -1 : 0;
        const int n = mbedtls_ssl_read(&ssl_, static_cast<unsigned char*>(data), capacity);
        if (n > 0)
            return n;
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE)
            return 0;
        if (n != 0 && n != MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY && n != MBEDTLS_ERR_SSL_CONN_EOF)
            log("receiving", n);
        return -1;
    }

    int send(const void* data, std::size_t size) override
    {
        if (!greet())
            return failed_ ? -1 : 0;
        const int n = mbedtls_ssl_write(&ssl_, static_cast<const unsigned char*>(data), size);
        if (n >= 0)
            return n;
        return n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE ? 0 : -1;
    }

private:
    // Whether the greeting is through (and the server who it should be).
    bool greet()
    {
        if (open_ || failed_)
            return open_;
        const int error = mbedtls_ssl_handshake(&ssl_);
        if (error == 0) {
            open_ = true;
        } else if (error != MBEDTLS_ERR_SSL_WANT_READ && error != MBEDTLS_ERR_SSL_WANT_WRITE) {
            failed_ = true;
            log("the server was not accepted", error);
            if (const uint32_t flags = mbedtls_ssl_get_verify_result(&ssl_);
                flags != 0 && flags != UINT32_MAX) {
                char why[256] = "";
                mbedtls_x509_crt_verify_info(why, sizeof(why), "PspTls:   ", flags);
                platform::system().log(why);
            }
        }
        return open_;
    }

    static int sendInner(void* self, const unsigned char* data, std::size_t size)
    {
        const int n = static_cast<TlsSocket*>(self)->inner_->send(data, size);
        return n > 0 ? n : n == 0 ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_CONN_EOF;
    }
    static int receiveInner(void* self, unsigned char* data, std::size_t size)
    {
        const int n = static_cast<TlsSocket*>(self)->inner_->receive(data, size);
        return n > 0 ? n : n == 0 ? MBEDTLS_ERR_SSL_WANT_READ : 0;
    }

    std::shared_ptr<Shared> shared_;
    std::unique_ptr<platform::StreamSocket> inner_;
    mbedtls_ssl_context ssl_{};
    bool open_ = false;
    bool failed_ = false;
};

} // namespace

std::unique_ptr<platform::StreamSocket> makeSecure(std::unique_ptr<platform::StreamSocket> inner,
                                                   const std::string& host)
{
    auto socket = std::make_unique<TlsSocket>(std::move(inner));
    if (!socket->setUp(host))
        return nullptr;
    return socket;
}

} // namespace psp
