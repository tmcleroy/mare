// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp's tools/check_netplay.cpp.
//
// Online play's connecting pieces, with no game and no network beyond this machine: the router's forward
// (port/portmap.h) against a UPnP router and NAT-PMP routers made here, the relay's TURN client (port/turn_client.h)
// against a scripted server, a strict network told from two STUN servers' answers, one player heard from two addresses in the
// handshake, and the ping (port/netplay.cpp).
#include "../port/netplay.h"
#include "../runtime/game.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
void Require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
} // namespace

namespace naomicomp {

struct NetplayTest {
    static Netplay::Settings Settings(bool hosting) {
        Netplay::Settings settings;
        settings.hosting = hosting;
        settings.name = hosting ? "Host" : "Guest";
        settings.service = "off";
        return settings;
    }

    // The router's forward (port/portmap.h): its pieces, then a UPnP router and a NAT-PMP router on this machine. The
    // UPnP one's description comes chunked with a relative control URL, its first AddPortMapping says the port is
    // taken (718), the next is made, its address outside is asked, and Close takes the forward away. The NAT-PMP one
    // forwards a port; another says an address outside that is private (another router in front), which is no use
    static void RouterForward() {
        using namespace portmap;
        Require(Tag("<s:Body><u:X><NewExternalIPAddress> 203.0.113.7 </NewExternalIPAddress></u:X></s:Body>", "NewExternalIPAddress") ==
                    "203.0.113.7", "a tag's text, trimmed");
        Require(Tag("<e:errorCode>718</e:errorCode>", "errorCode") == "718", "a tag with a namespace prefix");
        Require(SsdpLocation("HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=120\r\nLocation: http://198.51.100.1:5000/rootDesc.xml\r\n\r\n") ==
                    "http://198.51.100.1:5000/rootDesc.xml", "an SSDP answer's location");
        const std::string description = "<root><device><serviceList>"
                                        "<service><serviceType>urn:schemas-upnp-org:service:WANPPPConnection:1</serviceType><controlURL>/ppp</controlURL></service>"
                                        "<service><serviceType>urn:schemas-upnp-org:service:Layer3Forwarding:1</serviceType><controlURL>/l3f</controlURL></service>"
                                        "<service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType><controlURL>ctl/IPConn</controlURL></service>"
                                        "</serviceList></device></root>";
        const auto services = ForwardServices(description, "http://198.51.100.1:5000/rootDesc.xml");
        Require(services.size() == 2 && services[0].first == "http://198.51.100.1:5000/ctl/IPConn" && services[1].first == "http://198.51.100.1:5000/ppp",
                "the forwarding services, WANIPConnection first, relative URLs made whole");
        Require(Private(10u << 24 | 0x010203) && Private(ParseIp("172.20.0.1")) && Private(192u << 24 | 168u << 16 | 5) &&
                    Private(ParseIp("100.64.1.1")) && !Private(ParseIp("100.128.0.1")) && !Private(ParseIp("203.0.113.7")) &&
                    !Private(ParseIp("172.32.0.1")),
                "which addresses outside are private");

        const uint32_t loopback = ParseIp("127.0.0.1");
        // (a UPnP router: one connection at a time, each request answered and closed)
        detail::Handle listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in at = detail::Four(loopback, 0);
        socklen_t length = sizeof(at);
        Require(bind(listener, reinterpret_cast<sockaddr *>(&at), sizeof(at)) == 0 && listen(listener, 8) == 0 &&
                    getsockname(listener, reinterpret_cast<sockaddr *>(&at), &length) == 0,
                "the UPnP router's socket");
        const int httpPort = ntohs(at.sin_port);
        std::vector<std::string> asked;
        std::atomic<bool> stop{false};
        std::thread router([&] {
            while (!stop) {
                if (!detail::Ready(listener, 50)) continue;
                detail::Handle s = accept(listener, nullptr, nullptr);
                if (s == detail::kNone) continue;
                std::string request;
                char buffer[4096];
                while (detail::Ready(s, 500)) {
                    const int n = static_cast<int>(recv(s, buffer, sizeof(buffer), 0));
                    if (n <= 0) break;
                    request.append(buffer, n);
                    const size_t head = request.find("\r\n\r\n");
                    const size_t length = request.find("Content-Length: ");
                    if (head != std::string::npos && length != std::string::npos &&
                        request.size() >= head + 4 + strtoul(request.c_str() + length + 16, nullptr, 10)) {
                        break;
                    }
                }
                asked.push_back(request);
                std::string reply;
                if (request.compare(0, 4, "GET ") == 0) {
                    const std::string half1 = description.substr(0, 100), half2 = description.substr(100);
                    char sizes[2][16];
                    snprintf(sizes[0], sizeof(sizes[0]), "%zx", half1.size());
                    snprintf(sizes[1], sizeof(sizes[1]), "%zx", half2.size());
                    reply = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n" + std::string(sizes[0]) + "\r\n" + half1 + "\r\n" +
                            sizes[1] + "\r\n" + half2 + "\r\n0\r\n\r\n";
                } else if (request.find("#AddPortMapping") != std::string::npos) {
                    reply = request.find("<NewExternalPort>7845<") != std::string::npos
                                ? "HTTP/1.1 500 Internal Server Error\r\n\r\n<s:Envelope><s:Body><s:Fault><detail><UPnPError><errorCode>718</errorCode></UPnPError></detail></s:Fault></s:Body></s:Envelope>"
                                : "HTTP/1.1 200 OK\r\n\r\n<s:Envelope><s:Body><u:AddPortMappingResponse/></s:Body></s:Envelope>";
                } else if (request.find("#GetExternalIPAddress") != std::string::npos) {
                    reply = "HTTP/1.1 200 OK\r\n\r\n<s:Envelope><s:Body><u:GetExternalIPAddressResponse><NewExternalIPAddress>203.0.113.7</NewExternalIPAddress></u:GetExternalIPAddressResponse></s:Body></s:Envelope>";
                } else {
                    reply = "HTTP/1.1 200 OK\r\n\r\n";
                }
                send(s, reply.data(), static_cast<int>(reply.size()), 0);
                detail::Shut(s);
            }
        });
        Where where;
        where.location = "http://127.0.0.1:" + std::to_string(httpPort) + "/rootDesc.xml";
        where.local = loopback;
        where.search = false;
        const Mapping upnp = Open(7845, 3000, where);
        Close(upnp);
        stop = true;
        router.join();
        detail::Shut(listener);
        Require(upnp.ok && upnp.made && upnp.how == "UPnP", "the UPnP forward: " + upnp.why);
        Require(upnp.externalPort != 7845 && upnp.external == "203.0.113.7:" + std::to_string(upnp.externalPort),
                "a taken port: another one outside (" + upnp.external + ")");
        Require(upnp.control == "http://127.0.0.1:" + std::to_string(httpPort) + "/ctl/IPConn", "the WANIPConnection service used");
        int adds = 0;
        bool deleted = false, internal = false;
        for (const std::string &request : asked) {
            adds += request.find("#AddPortMapping") != std::string::npos;
            internal |= request.find("<NewInternalClient>127.0.0.1</NewInternalClient>") != std::string::npos &&
                        request.find("<NewInternalPort>7845</NewInternalPort>") != std::string::npos &&
                        request.find("<NewProtocol>UDP</NewProtocol>") != std::string::npos;
            deleted |= request.find("#DeletePortMapping") != std::string::npos &&
                       request.find("<NewExternalPort>" + std::to_string(upnp.externalPort) + "<") != std::string::npos;
        }
        Require(adds == 2 && internal, "AddPortMapping twice, for this machine's UDP port");
        Require(deleted, "Close takes the UPnP forward away");

        // (NAT-PMP routers: one with an address outside the internet's, one with a private one)
        // (the private one made from its numbers: the audit keeps home-network addresses out of the sources)
        for (const std::string &outside : {std::string("198.51.100.9"), Ip(10u << 24 | 2)}) {
            detail::Handle pmp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            sockaddr_in self = detail::Four(loopback, 0);
            socklen_t size = sizeof(self);
            Require(bind(pmp, reinterpret_cast<sockaddr *>(&self), sizeof(self)) == 0 && getsockname(pmp, reinterpret_cast<sockaddr *>(&self), &size) == 0,
                    "the NAT-PMP router's socket");
            std::atomic<bool> done{false};
            const uint32_t address = ParseIp(outside);
            std::thread answers([&] {
                while (!done) {
                    if (!detail::Ready(pmp, 50)) continue;
                    uint8_t in[64];
                    sockaddr_in from{};
                    socklen_t fromLength = sizeof(from);
                    const int got = static_cast<int>(recvfrom(pmp, reinterpret_cast<char *>(in), sizeof(in), 0, reinterpret_cast<sockaddr *>(&from), &fromLength));
                    if (got < 2 || in[0] != 0) continue;
                    std::vector<uint8_t> out;
                    if (in[1] == 0) {
                        out = {0, 128, 0, 0, 0, 0, 0, 1, static_cast<uint8_t>(address >> 24), static_cast<uint8_t>(address >> 16),
                               static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address)};
                    } else if (in[1] == 1 && got >= 12) {
                        out = {0, 129, 0, 0, 0, 0, 0, 1, in[4], in[5], 0x9C, 0x40, in[8], in[9], in[10], in[11]}; // (port 40000)
                    }
                    sendto(pmp, reinterpret_cast<const char *>(out.data()), static_cast<int>(out.size()), 0, reinterpret_cast<sockaddr *>(&from), fromLength);
                }
            });
            Where natPmp;
            natPmp.natPmp = loopback;
            natPmp.natPmpPort = ntohs(self.sin_port);
            natPmp.local = loopback;
            natPmp.search = false;
            const Mapping map = Open(7845, 3000, natPmp);
            done = true;
            answers.join();
            detail::Shut(pmp);
            Require(map.made && map.how == "NAT-PMP" && map.externalPort == 40000 && map.external == outside + ":40000",
                    "the NAT-PMP forward: " + map.external + " " + map.why);
            Require(map.ok == !Private(address), "a private address outside is no use: " + outside);
            Require(map.ok || map.why.find("private") != std::string::npos, "why a private address is no use: " + map.why);
        }
        // (no router at all: an answer in time, with why)
        Where nobody;
        nobody.local = loopback;
        nobody.natPmp = loopback;
        nobody.natPmpPort = 9; // (discard: nothing answers)
        nobody.search = false;
        const uint64_t began = detail::Now();
        const Mapping none = Open(7845, 3000, nobody);
        Require(!none.ok && !none.made && none.why.find("NAT-PMP: no answer") != std::string::npos, "no router: " + none.why);
        Require(detail::Now() - began < 2500, "no router: given up on before the time is over");
    }

    // The relay's TURN client (port/turn_client.h): its digests against their standards' examples, the addresses it keeps off
    // the relay, and an allocation against a scripted server: the first request unsigned, the 401's realm and nonce,
    // the request again signed with MD5(user:realm:password), the relayed address, a permission, a peer's packet
    static void TurnClient() {
        const auto hex = [](const uint8_t *data, size_t size) {
            static const char *digits = "0123456789abcdef";
            std::string out;
            for (size_t i = 0; i < size; ++i) out += digits[data[i] >> 4], out += digits[data[i] & 15];
            return out;
        };
        const auto md5 = turn::Md5("abc");
        Require(hex(md5.data(), 16) == "900150983cd24fb0" "d6963f7d28e17f72", "MD5 of abc");
        const std::string jefe = "Jefe", what = "what do ya want for nothing?";
        const auto mac = turn::HmacSha1({jefe.begin(), jefe.end()}, {what.begin(), what.end()});
        Require(hex(mac.data(), 20) == "effcdf6ae5eb2fa2d274" "16d5f184df9c259a7c79", "HMAC-SHA1 (RFC 2202, case 2)");
        const std::string nine = "123456789";
        Require(turn::Crc32(reinterpret_cast<const uint8_t *>(nine.data()), 9) == 0xCBF43926u, "CRC-32 of 123456789");
        const uint32_t cloudflare = 0x8D654B01; // (141.101.75.1: a relay on the internet)
        Require(turn::Unrelayable(0xC0A80105, cloudflare) && turn::Unrelayable(0x0A000001, cloudflare) &&
                    turn::Unrelayable(0x7F000001, cloudflare) && turn::Unrelayable(0x64400001, cloudflare) &&
                    !turn::Unrelayable(0xCB007107, cloudflare),
                "private addresses kept off an internet relay, public ones not");
        Require(!turn::Unrelayable(0xC0A80122, 0xC0A80105) && turn::Unrelayable(0x0A000001, 0xC0A80105),
                "a test relay on a private network reaches only that network");

        turn::Client client;
        client.Start("user", "pass", 1000, 7);
        auto out = client.Tick(1000);
        turn::Parsed first;
        Require(out.size() == 1 && turn::Parse(out[0].data(), out[0].size(), first) && first.type == turn::kAllocate &&
                    first.Find(turn::kTransport) && !first.Find(turn::kIntegrity) && first.Find(turn::kFingerprint),
                "the first Allocate was not one unsigned request with its transport and fingerprint");
        const auto answer = [](uint16_t type, const std::array<uint8_t, 12> &id) { return turn::Writer(type, id); };
        turn::Writer challenge = answer(turn::kAllocateError, first.id);
        const uint8_t unauthorized[4] = {0, 0, 4, 1};
        challenge.Attribute(turn::kErrorCode, unauthorized, 4);
        challenge.Text(turn::kRealm, "example.org");
        challenge.Text(turn::kNonce, "n0nce");
        std::vector<uint8_t> payload;
        uint32_t ip = 0;
        int port = 0;
        Require(client.Take(challenge.out.data(), challenge.out.size(), payload, ip, port, 1010) == turn::Client::Took::Ours,
                "the 401 was not taken");
        out = client.Tick(1010);
        turn::Parsed signedAsk;
        Require(out.size() == 1 && turn::Parse(out[0].data(), out[0].size(), signedAsk) && signedAsk.type == turn::kAllocate &&
                    signedAsk.Text(turn::kUsername) == "user" && signedAsk.Text(turn::kRealm) == "example.org" &&
                    signedAsk.Text(turn::kNonce) == "n0nce",
                "the Allocate again did not carry the username, realm and nonce");
        // (its integrity: the HMAC, by MD5(user:realm:pass), of the message up to it with the length counting it)
        const turn::Parsed::Item *integrity = signedAsk.Find(turn::kIntegrity);
        Require(integrity && integrity->size == 20, "the Allocate again was not signed");
        const size_t upTo = static_cast<size_t>(integrity->value - 4 - out[0].data());
        std::vector<uint8_t> covered(out[0].begin(), out[0].begin() + static_cast<long>(upTo));
        covered[2] = static_cast<uint8_t>((upTo - 20 + 24) >> 8), covered[3] = static_cast<uint8_t>(upTo - 20 + 24);
        const auto key = turn::Md5("user:example.org:pass");
        const auto expected = turn::HmacSha1({key.begin(), key.end()}, covered);
        Require(memcmp(expected.data(), integrity->value, 20) == 0, "the Allocate's MESSAGE-INTEGRITY was wrong");
        turn::Writer granted = answer(turn::kAllocateOk, signedAsk.id);
        granted.Address(turn::kRelayed, 0xCB007107, 50123);
        Require(client.Take(granted.out.data(), granted.out.size(), payload, ip, port, 1020) == turn::Client::Took::Ours &&
                    client.Ready() && client.RelayIp() == 0xCB007107 && client.RelayPort() == 50123,
                "the relayed address was not taken");
        client.Permit(0xC6336401); // (198.51.100.1)
        client.Permit(0xC0A80105); // (a LAN's: not asked for)
        out = client.Tick(1030);
        turn::Parsed permission;
        Require(out.size() == 1 && turn::Parse(out[0].data(), out[0].size(), permission) && permission.type == turn::kPermission &&
                    std::count_if(permission.items.begin(), permission.items.end(),
                                  [](const turn::Parsed::Item &item) { return item.type == turn::kPeer; }) == 1,
                "the CreatePermission did not ask for the public peer alone");
        turn::Writer data = answer(turn::kData, {});
        data.Address(turn::kPeer, 0xC6336401, 7845);
        const uint8_t game[3] = {'N', 'A', 'O'};
        data.Attribute(turn::kDataAttr, game, 3);
        Require(client.Take(data.out.data(), data.out.size(), payload, ip, port, 1040) == turn::Client::Took::Data && ip == 0xC6336401 &&
                    port == 7845 && payload == std::vector<uint8_t>(game, game + 3),
                "a peer's packet through the relay was not given out");
        const auto wrapped = client.Wrap(0xC6336401, 7845, game, 3);
        turn::Parsed sent;
        Require(turn::Parse(wrapped.data(), wrapped.size(), sent) && sent.type == turn::kSend && sent.Address(turn::kPeer, ip, port) &&
                    ip == 0xC6336401 && sent.Find(turn::kDataAttr) && sent.Find(turn::kDataAttr)->size == 3,
                "a packet for a peer was not a Send indication");
        // (nothing to send for a while: a word to the server all the same, so the router keeps the port it knows this by)
        turn::Parsed word;
        const auto kept = client.Tick(16100);
        Require(std::any_of(kept.begin(), kept.end(), [&](const auto &m) { return turn::Parse(m.data(), m.size(), word) && word.type == turn::kBinding; }),
                "an idle relay's port was not kept open");
        // (a request unanswered: sent again, and after 5 seconds the relay is given up)
        turn::Client silent;
        silent.Start("user", "pass", 0, 9);
        Require(silent.Tick(0).size() == 1 && silent.Tick(600).size() == 1 && !silent.Failed(), "an unanswered request was not sent again");
        silent.Tick(5600);
        Require(silent.Failed(), "a server that never answered was not given up");
    }

    // A strict network (a symmetric or carrier-grade NAT): the two STUN servers see this socket at two ports; one that
    // keeps one address shows the same to both, and an answer from neither server, or for another request, is not counted
    static void StrictNetwork() {
        const auto answer = [](const std::array<uint8_t, 12> &id, uint32_t ip, int port) {
            std::vector<uint8_t> p = {0x01, 0x01, 0x00, 0x0C, 0x21, 0x12, 0xA4, 0x42};
            p.insert(p.end(), id.begin(), id.end());
            const int xport = port ^ 0x2112;
            const uint32_t xip = ip ^ 0x2112A442u;
            for (int b : {0x00, 0x20, 0x00, 0x08, 0x00, 0x01, xport >> 8, xport & 0xFF, static_cast<int>(xip >> 24),
                          static_cast<int>((xip >> 16) & 0xFF), static_cast<int>((xip >> 8) & 0xFF), static_cast<int>(xip & 0xFF)}) {
                p.push_back(static_cast<uint8_t>(b));
            }
            return p;
        };
        for (const bool strict : {true, false}) {
            Netplay net(Settings(false));
            NetAddress one, two, other;
            std::string error;
            Require(UdpSocket::Resolve("127.0.0.1", 3478, one, error) && UdpSocket::Resolve("127.0.0.2", 19302, two, error) &&
                        UdpSocket::Resolve("127.0.0.3", 3478, other, error),
                    "stun addresses: " + error);
            net.stunServers = {one, two};
            net.stunId = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
            const uint32_t ip = 0xCB007107; // (203.0.113.7)
            Require(net.StrictNetwork() < 0, "a network was judged before STUN answered");
            auto first = answer(net.stunId, ip, 40000);
            Require(net.TakeStun(first.data(), static_cast<int>(first.size()), one) && net.seenAs == "203.0.113.7:40000",
                    "the first STUN answer was not read");
            auto stray = answer(net.stunId, ip, 50000);
            net.TakeStun(stray.data(), static_cast<int>(stray.size()), other);
            auto stale = answer({}, ip, 50000);
            net.TakeStun(stale.data(), static_cast<int>(stale.size()), two);
            Require(net.StrictNetwork() < 0, "an answer from no server, or for another request, judged the network");
            auto second = answer(net.stunId, ip, strict ? 40001 : 40000);
            net.TakeStun(second.data(), static_cast<int>(second.size()), two);
            Require(net.StrictNetwork() == (strict ? 1 : 0), strict ? "a strict network was not seen" : "a network keeping one address was called strict");
            Require(net.seenAs == "203.0.113.7:40000", "the address told the others changed with the second answer");
        }
    }


    // Preferred side (Netplay::PickSides): one who wants a side gets it, both wanting the same one is picked at random (both
    // ways seen), neither leaves the host player 1; and the side wanted rides in the hello's flags
    static void PreferredSides() {
        const auto hostPlayer = [](int mine, int theirs) {
            Netplay host(Settings(true));
            host.settings.side = mine;
            host.PickSides(theirs);
            Require(host.Local() + host.remote == 1, "preferred sides: both players on one side");
            return host.Local();
        };
        Require(hostPlayer(0, 0) == 0, "no preference: the host is not player 1");
        Require(hostPlayer(2, 0) == 1, "the host's Player 2 not given");
        Require(hostPlayer(0, 1) == 1, "the joiner's Player 1 not given");
        Require(hostPlayer(1, 0) == 0 && hostPlayer(0, 2) == 0, "a preference for the usual sides changed them");
        Require(hostPlayer(2, 1) == 1 && hostPlayer(1, 2) == 0, "different preferences not both given");
        bool sawHostOne = false, sawHostTwo = false;
        for (int i = 0; i < 200 && !(sawHostOne && sawHostTwo); ++i) {
            const int host = hostPlayer(1, 1);
            sawHostOne = sawHostOne || host == 0;
            sawHostTwo = sawHostTwo || host == 1;
        }
        Require(sawHostOne && sawHostTwo, "the same preference was not picked at random");
    }

    // A game of nothing, for the handshake: its board memories go to the joining side
    struct NoGame : NetGame {
        std::vector<uint8_t> memories = std::vector<uint8_t>(5000, 0x5A), took;
        uint64_t Frame() const override { return 0; }
        void Keep(rollback::State &) override {}
        void PutBack(const rollback::State &) override {}
        void Step(const uint16_t *, bool) override {}
        uint32_t StateHash() override { return 0; }
        size_t SoundHeld() const override { return 0; }
        void SoundCut(size_t) override {}
        std::vector<uint8_t> BoardMemories() override { return memories; }
        bool TakeBoardMemories(const std::vector<uint8_t> &m) override {
            took = m;
            return true;
        }
        std::string GameId() const override { return "none"; }
        std::string GameName() const override { return "None"; }
        std::string SetName() const override { return "none"; }
        uint32_t BuildHash() const override { return 7; }
        int Feature(const std::string &) const override { return 0; }
        void SetFeatureForNow(const std::string &, int) override {}
    };
    static NetAddress At(const UdpSocket &socket) {
        NetAddress address;
        std::string error;
        Require(UdpSocket::Resolve("127.0.0.1", socket.LocalPort(), address, error), "address: " + error);
        return address;
    }

    // One machine heard from two addresses in the handshake, as when the relay's copy of a packet comes first and a direct one
    // a moment later. Between the two real sides stands a network that shows each packet from one address and lets answers
    // through at another only: `hostSide`, the host hears the joiner's hello from A, then B, and the joiner hears B alone;
    // otherwise the host's packets come to the joiner from an address other than the one its welcome came from
    static void TwoWays(bool hostSide) {
        std::string error;
        NoGame hostGame, joinGame;
        Netplay::Settings hosting = Settings(true), joining = Settings(false);
        hosting.port = 0;
        Netplay host(hosting), *joinAt = nullptr;
        Require(host.Begin(hostGame, error), "the host: " + error);
        UdpSocket a, b; // (the network's two addresses)
        Require(a.Open(0, error) && b.Open(0, error), "the network: " + error);
        joining.address = "127.0.0.1:" + std::to_string(a.LocalPort());
        Netplay join(joining);
        joinAt = &join;
        Require(join.Begin(joinGame, error), "the joiner: " + error);
        join.candidates = {At(a), At(b)};
        NetAddress hostAddress, joinAddress, from;
        Require(UdpSocket::Resolve("127.0.0.1", host.socket.LocalPort(), hostAddress, error) &&
                    UdpSocket::Resolve("127.0.0.1", join.socket.LocalPort(), joinAddress, error), "the sides' addresses");
        int hostSays = 0, joinSays = 0, toJoin = 0;
        uint8_t packet[2048];
        for (int step = 0; step < 1500 && !(hostSays && joinSays); ++step) {
            if (!hostSays) hostSays = host.Waiting(hostGame, error);
            if (!joinSays) joinSays = joinAt->Waiting(joinGame, error);
            Require(hostSays >= 0 && joinSays >= 0, "the handshake ended: " + error);
            if (joinSays) join.SendInputs(); // (the match is on for it: its controls tell the host)
            for (UdpSocket *way : {&a, &b}) {
                for (int got; (got = way->Receive(packet, sizeof(packet), from)) >= 0;) {
                    const size_t size = static_cast<size_t>(got);
                    if (from == joinAddress) {
                        way->Send(hostAddress, packet, size);
                    } else if (hostSide) {
                        if (way == &b) b.Send(joinAddress, packet, size); // (what goes back to A is lost)
                    } else {
                        (toJoin++ ? b : a).Send(joinAddress, packet, size); // (the welcome from A, all else from B)
                    }
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Require(joinSays == 1, "the joiner never had the match");
        Require(hostSays == 1, "the host never had the match");
        Require(joinGame.took == hostGame.memories, "the host's memories did not come whole");
    }
    static void HostHearsTwoWays() { TwoWays(true); }
    static void JoinerHearsTwoWays() { TwoWays(false); }

    // ... and nobody else is taken for them, in the handshake or in the match
    static void Strangers() {
        std::string error;
        NoGame game;
        Netplay::Settings hosting = Settings(true);
        hosting.port = 0;
        Netplay host(hosting);
        Require(host.Begin(game, error), "the host: " + error);
        UdpSocket first, other;
        Require(first.Open(0, error) && other.Open(0, error), "sockets: " + error);
        const NetAddress hostAddress = At(host.socket.raw);
        Netplay::Settings joining = Settings(false);
        joining.address = "127.0.0.1:1";
        Netplay one(joining), two(joining);
        Require(one.Begin(game, error) && two.Begin(game, error), "the joiners: " + error);
        Require(one.ourId && two.ourId && one.ourId != two.ourId, "two copies with one number");
        const auto settle = [&] {
            for (int n = 0; n < 40; ++n) {
                Require(host.Waiting(game, error) == 0, "the match began by itself");
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        first.Send(hostAddress, one.greeting.data(), one.greeting.size());
        settle();
        Require(host.found && host.peer == At(first), "the first to say hello is not the other player");
        other.Send(hostAddress, two.greeting.data(), two.greeting.size());
        settle();
        Require(host.peer == At(first) && !host.Theirs(At(other)), "a second player was taken for the first");
        other.Send(hostAddress, one.greeting.data(), one.greeting.size());
        settle();
        Require(host.peer == At(first), "a hello alone moved the match to another address");
        Require(host.Theirs(At(other)) && host.peer == At(other), "the player's second address is not known");
        host.Forget();
        Require(!host.found && host.theirs.empty() && !host.answered, "a player who left is still there");
    }

    // The ping is what the way takes, not the frame each side's packets wait to be read; never 0 once there is one
    static void PingTimed() {
        std::string error;
        UdpSocket from, to;
        Require(from.Open(0, error) && to.Open(0, error), "sockets: " + error);
        const auto now = [] {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        };
        const uint8_t word[5] = {1, 2, 3, 4, 5};
        const int64_t before = now();
        from.Send(At(to), word, sizeof(word));
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        uint8_t packet[64];
        NetAddress sender;
        Require(to.Receive(packet, sizeof(packet), sender) == 5 && sender == At(from), "the packet did not come");
        Require(static_cast<int64_t>(to.Arrived()) - before < 300, "a packet's time is when it was read, not when it came");
        Netplay net(Settings(true));
        Require(net.Ping() == 0, "a ping before any packet");
        net.ping = 0.2;
        Require(net.Ping() == 1, "a ping of 0 between two machines");
        net.ping = 41.6;
        Require(net.Ping() == 42, "a ping with something taken off");
    }

    // Free play and the rest of a game's own page go from the host to both, whichever name the page has; the cheats and
    // the training stay off
    static void SharedFeatures() {
        for (const char *page : {"Game", "Arcade"}) {
            Require(NetShared("free_play", page) == NetShare::Host, "free play is the host's");
            Require(NetShared("straight_to_title", page) == NetShare::Host, "straight to the title is the host's");
            Require(NetShared("socd", page) == NetShare::Own, "the SOCD cleaner is each player's own");
        }
        Require(!NetPage("A page nobody named"), "a page not in the table is told apart");
        for (const recomp::FeatureInfo &feature : AllFeatures()) {
            Require(NetPage(feature.category).has_value(), "every feature's page is in netplay.cpp's NetPage");
            Require(feature.name != "free_play" || NetShared(feature.name, feature.category) == NetShare::Host, "this game's free play is the host's");
        }
        Require(NetShared("infinite_health", "Cheats") == NetShare::Off, "a cheat is off");
        Require(NetShared("rewind", "Game") == NetShare::Off, "rewind is off");
    }

    static void Run() {
        for (const auto &[name, run] : std::initializer_list<std::pair<const char *, void (*)()>>{
                 {"free play and the game's page shared, the cheats off", SharedFeatures},
                 {"preferred sides: given, both the same at random", PreferredSides},
                 {"one player heard two ways in the handshake: at the host", HostHearsTwoWays},
                 {"... and at the joiner", JoinerHearsTwoWays},
                 {"a stranger is never taken for the other player", Strangers},
                 {"the ping timed as packets come", PingTimed},
                 {"a strict network from two STUN servers' answers", StrictNetwork},
                 {"the relay's TURN client: digests, private addresses, an allocation", TurnClient},
                 {"the router's forward: UPnP (a taken port, chunked description), NAT-PMP, a private address, no router", RouterForward}}) {
            run();
            std::cout << "PASS: " << name << '\n';
        }
    }
};

} // namespace naomicomp

int main() {
    try {
        naomicomp::NetplayTest::Run();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
