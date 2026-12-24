// Nexus Sovereign Android Native Bridge (C++20 + Android NDK/JNI + POSIX)
// Zero OpenSSL dependency: includes pure C++20 FIPS 180-4 SHA-256 + constant-time pin check.

#include <jni.h>
#include <android/log.h>
#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr const char* kLogTag = "NexusNativeJNI";

inline uint32_t rotr32(uint32_t x, uint32_t n) noexcept {
  return (x >> n) | (x << (32U - n));
}

// Pure C++20 FIPS 180-4 SHA-256 implementation (no external crypto libraries required)
std::string sha256Hex(const uint8_t* data, size_t len) {
  static constexpr std::array<uint32_t, 64> k = {
      0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
      0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
      0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
      0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
      0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
      0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
      0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
      0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
      0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
      0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
      0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
      0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
      0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
      0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
      0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
      0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U,
  };

  std::array<uint32_t, 8> h = {
      0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
      0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U,
  };

  const uint64_t bitLen = static_cast<uint64_t>(len) * 8ULL;
  const size_t paddedLen = ((len + 9 + 63) / 64) * 64;
  std::vector<uint8_t> msg(paddedLen, 0);
  if (data && len > 0) {
    std::memcpy(msg.data(), data, len);
  }
  msg[len] = 0x80U;
  for (int i = 0; i < 8; ++i) {
    msg[paddedLen - 1 - i] = static_cast<uint8_t>((bitLen >> (i * 8)) & 0xffU);
  }

  for (size_t offset = 0; offset < paddedLen; offset += 64) {
    std::array<uint32_t, 64> w{};
    for (int i = 0; i < 16; ++i) {
      const size_t idx = offset + static_cast<size_t>(i) * 4;
      w[i] = (static_cast<uint32_t>(msg[idx]) << 24) |
             (static_cast<uint32_t>(msg[idx + 1]) << 16) |
             (static_cast<uint32_t>(msg[idx + 2]) << 8) |
             static_cast<uint32_t>(msg[idx + 3]);
    }
    for (int i = 16; i < 64; ++i) {
      const uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];

    for (int i = 0; i < 64; ++i) {
      const uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
      const uint32_t ch = (e & f) ^ ((~e) & g);
      const uint32_t temp1 = hh + S1 + ch + k[i] + w[i];
      const uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
      const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const uint32_t temp2 = S0 + maj;
      hh = g; g = f; f = e; e = d + temp1;
      d = c; c = b; b = a; a = temp1 + temp2;
    }

    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
  }

  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(64);
  for (uint32_t word : h) {
    for (int shift = 28; shift >= 0; shift -= 4) {
      out.push_back(kHex[(word >> shift) & 0x0fU]);
    }
  }
  return out;
}

std::string normalizePinHex(std::string_view input) {
  std::string out;
  out.reserve(64);
  for (char ch : input) {
    if (ch == ':' || ch == ' ' || ch == '-') continue;
    if (std::isxdigit(static_cast<unsigned char>(ch))) {
      out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
  }
  return out;
}

bool constantTimeEquals(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size() || a.empty()) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    diff |= static_cast<uint8_t>(a[i] ^ b[i]);
  }
  return diff == 0;
}

bool probeTcpEndpoint(const std::string& host, int port, int timeoutMs) {
  if (host.empty() || port < 1 || port > 65535) return false;
  struct addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  struct addrinfo* res = nullptr;
  const std::string portStr = std::to_string(port);
  if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res) {
    return false;
  }

  bool reachable = false;
  for (struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
    const int fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (fd < 0) continue;

    const int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    int rc = connect(fd, p->ai_addr, p->ai_addrlen);
    if (rc == 0) {
      reachable = true;
      close(fd);
      break;
    }
    if (errno == EINPROGRESS) {
      struct pollfd pfd{};
      pfd.fd = fd;
      pfd.events = POLLOUT;
      const int pr = poll(&pfd, 1, timeoutMs > 0 ? timeoutMs : 2000);
      if (pr > 0 && (pfd.revents & POLLOUT)) {
        int soErr = 0;
        socklen_t soLen = sizeof(soErr);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &soErr, &soLen) == 0 && soErr == 0) {
          reachable = true;
          close(fd);
          break;
        }
      }
    }
    close(fd);
  }
  freeaddrinfo(res);
  return reachable;
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM*, void*) {
  __android_log_print(ANDROID_LOG_INFO, kLogTag, "Nexus C++20 JNI bridge loaded (SHA-256 FIPS 180-4 ready)");
  return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_nexus_sovereign_MainActivity_nativeProbeNexusEndpoint(
    JNIEnv* env, jobject, jstring jHost, jint port, jint timeoutMs) {
  if (!jHost) return JNI_FALSE;
  const char* rawHost = env->GetStringUTFChars(jHost, nullptr);
  if (!rawHost) return JNI_FALSE;
  const std::string host(rawHost);
  env->ReleaseStringUTFChars(jHost, rawHost);
  return probeTcpEndpoint(host, static_cast<int>(port), static_cast<int>(timeoutMs)) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_nexus_sovereign_MainActivity_nativeVerifyCertPinSha256(
    JNIEnv* env, jobject, jbyteArray jCertDer, jstring jExpectedPinHex) {
  if (!jCertDer || !jExpectedPinHex) return JNI_FALSE;
  const jsize certLen = env->GetArrayLength(jCertDer);
  if (certLen <= 0 || certLen > 65536) return JNI_FALSE;

  jbyte* certBytes = env->GetByteArrayElements(jCertDer, nullptr);
  const char* rawPin = env->GetStringUTFChars(jExpectedPinHex, nullptr);
  if (!certBytes || !rawPin) {
    if (certBytes) env->ReleaseByteArrayElements(jCertDer, certBytes, JNI_ABORT);
    if (rawPin) env->ReleaseStringUTFChars(jExpectedPinHex, rawPin);
    return JNI_FALSE;
  }

  const std::string actualHash = sha256Hex(reinterpret_cast<const uint8_t*>(certBytes), static_cast<size_t>(certLen));
  const std::string expectedNorm = normalizePinHex(rawPin);
  env->ReleaseByteArrayElements(jCertDer, certBytes, JNI_ABORT);
  env->ReleaseStringUTFChars(jExpectedPinHex, rawPin);

  const bool matched = expectedNorm.size() == 64 && constantTimeEquals(actualHash, expectedNorm);
  __android_log_print(ANDROID_LOG_INFO, kLogTag, "Cert pin verification: %s", matched ? "MATCH" : "REJECT");
  return matched ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_nexus_sovereign_MainActivity_nativeValidatePinFormat(
    JNIEnv* env, jobject, jstring jPin) {
  if (!jPin) return JNI_FALSE;
  const char* rawPin = env->GetStringUTFChars(jPin, nullptr);
  if (!rawPin) return JNI_FALSE;
  const std::string pin(rawPin);
  env->ReleaseStringUTFChars(jPin, rawPin);
  if (pin.size() < 4 || pin.size() > 16) return JNI_FALSE;
  for (char c : pin) {
    if (!std::isdigit(static_cast<unsigned char>(c))) return JNI_FALSE;
  }
  return JNI_TRUE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_nexus_sovereign_MainActivity_nativeGetRuntimeTelemetry(
    JNIEnv* env, jobject) {
  static constexpr const char* kTestVec = "abc";
  const std::string selfHash = sha256Hex(reinterpret_cast<const uint8_t*>(kTestVec), 3);
  const bool fipsOk = constantTimeEquals(
      selfHash, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  const std::string json = std::string("{\"cppStandard\":20,\"sha256FipsSelfTest\":") +
                           (fipsOk ? "true" : "false") +
                           ",\"engine\":\"nexus_native\"}";
  return env->NewStringUTF(json.c_str());
}
