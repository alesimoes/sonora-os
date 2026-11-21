// SPDX-License-Identifier: GPL-3.0-or-later
//
// A one-connection TLS server on loopback for the transport tests, with a
// self-signed certificate made at run time (no key material in the tree).
// Nothing here reaches beyond 127.0.0.1.
#pragma once

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>

namespace tls_test {

// A self-signed certificate for `dns_name`, its key, and the PEM on disk.
struct SelfSigned {
    EVP_PKEY* key = nullptr;
    X509* cert = nullptr;
    std::string pem_path;

    SelfSigned(const std::string& dns_name, const std::string& pem_file) : pem_path(pem_file) {
        key = EVP_EC_gen("P-256");
        cert = X509_new();
        X509_set_version(cert, 2);
        ASN1_INTEGER_set(X509_get_serialNumber(cert), 1);
        X509_gmtime_adj(X509_getm_notBefore(cert), -60);
        X509_gmtime_adj(X509_getm_notAfter(cert), 3600);
        X509_set_pubkey(cert, key);
        X509_NAME* name = X509_get_subject_name(cert);
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                                   reinterpret_cast<const unsigned char*>(dns_name.c_str()),
                                   -1, -1, 0);
        X509_set_issuer_name(cert, name);
        X509V3_CTX ctx;
        X509V3_set_ctx_nodb(&ctx);
        X509V3_set_ctx(&ctx, cert, cert, nullptr, nullptr, 0);
        add_ext(ctx, NID_subject_alt_name, ("DNS:" + dns_name).c_str());
        add_ext(ctx, NID_basic_constraints, "critical,CA:TRUE");
        X509_sign(cert, key, EVP_sha256());
        if (FILE* f = std::fopen(pem_path.c_str(), "w")) {
            PEM_write_X509(f, cert);
            std::fclose(f);
        }
    }
    ~SelfSigned() {
        X509_free(cert);
        EVP_PKEY_free(key);
        std::remove(pem_path.c_str());
    }
    void add_ext(X509V3_CTX& ctx, int nid, const char* value) {
        X509_EXTENSION* ext = X509V3_EXT_conf_nid(nullptr, &ctx, nid, value);
        X509_add_ext(cert, ext, -1);
        X509_EXTENSION_free(ext);
    }
};

// Accepts one connection on 127.0.0.1, completes the TLS handshake if the
// client agrees, reads one request and sends `reply`.
struct Server {
    int fd = -1;
    int port = 0;
    std::string seen;              // decrypted request bytes the server got
    std::atomic<bool> handshake_ok{false};
    std::atomic<bool> accepted{false};
    std::thread th;

    Server(const SelfSigned& id, std::string reply) {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a);
        socklen_t l = sizeof a;
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &l);
        port = ntohs(a.sin_port);
        ::listen(fd, 4);
        th = std::thread([this, &id, reply] { serve(id, reply); });
    }
    ~Server() {
        ::shutdown(fd, SHUT_RDWR);
        ::close(fd);
        if (th.joinable()) th.join();
    }
    std::string url(const std::string& host) const {
        return "https://" + host + ":" + std::to_string(port) + "/v1/messages";
    }

private:
    void serve(const SelfSigned& id, const std::string& reply) {
        int c = ::accept(fd, nullptr, nullptr);
        if (c < 0) return;
        accepted = true;
        SSL_CTX* ctx = SSL_CTX_new(TLS_server_method());
        SSL_CTX_use_certificate(ctx, id.cert);
        SSL_CTX_use_PrivateKey(ctx, id.key);
        SSL* ssl = SSL_new(ctx);
        SSL_set_fd(ssl, c);
        if (SSL_accept(ssl) == 1) {
            handshake_ok = true;
            read_request(ssl);
            SSL_write(ssl, reply.data(), static_cast<int>(reply.size()));
            SSL_shutdown(ssl);
        }
        SSL_free(ssl);
        SSL_CTX_free(ctx);
        ::close(c);
    }
    void read_request(SSL* ssl) {
        char b[4096];
        for (;;) {
            int n = SSL_read(ssl, b, sizeof b);
            if (n <= 0) return;
            seen.append(b, static_cast<std::size_t>(n));
            auto he = seen.find("\r\n\r\n");
            auto cl = seen.find("Content-Length: ");
            if (he != std::string::npos && cl != std::string::npos &&
                seen.size() >= he + 4 + std::stoul(seen.substr(cl + 16)))
                return;
        }
    }
};

}  // namespace tls_test
