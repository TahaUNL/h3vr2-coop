// No memory is taken from the system once the traffic is steady.
#include <malloc.h>

#include <atomic>
#include <cstdlib>
#include <new>

#include "memory_use.hpp"
#include "session_helpers.hpp"

namespace {
std::atomic<long long> g_allocations{0}, g_bytes{0};
}

void* operator new(std::size_t size) {
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    g_allocations++;
    g_bytes += (long long)_msize(p);
    return p;
}
void operator delete(void* p) noexcept {
    if (p) g_bytes -= (long long)_msize(p);
    std::free(p);
}
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

long long bytes_in_use() { return g_bytes; }

using namespace coop;
using namespace coop::net;

namespace {

struct Counter : SessionListener {
    long long messages = 0;
    void on_message(PeerId, Delivery, Bytes) override { messages++; }
};

long long steady_traffic(const LinkQuality& quality, long long& messages) {
    QuietLog quiet;
    SimNetwork net(1);
    net.quality = quality;
    Counter lh, la, lb;
    SessionConfig config;
    config.seed = 1;
    auto socket = net.open(kDefaultPort);
    const Endpoint at = socket->local();
    auto host = Session::host(std::move(socket), config, lh);
    config.seed = 2;
    auto a = Session::join(net.open(), at, config, la);
    config.seed = 3;
    auto b = Session::join(net.open(), at, config, lb);
    const std::vector<u8> payload(3000);
    int frame = 0;
    const auto run = [&](double seconds) {
        for (int i = 0; i < int(seconds * 72); i++, frame++) {
            net.now += 1 / 72.0;
            for (Session* s : {host.get(), a.get(), b.get()}) s->receive(net.now);
            for (Session* s : {host.get(), a.get(), b.get()}) {
                for (int d = 0; d < 4; d++) {
                    const size_t size = size_t(20 + (frame * 37 + d * 211) % 900);
                    s->send_to_all(Bytes(payload).first(size), Delivery(d));
                }
                if (frame % 20 == 0) s->send_to_all(payload, Delivery(2 + frame / 20 % 2));
                s->flush(net.now);
            }
        }
    };
    run(60);
    const long long before = g_allocations;
    const long long told = lh.messages + la.messages + lb.messages;
    run(60);
    messages = lh.messages + la.messages + lb.messages - told;
    return g_allocations - before;
}

TEST(Memory_NothingIsAllocatedInSteadyTraffic) {
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
    std::printf("    not measured: the checked library allocates by itself\n");
#else
    long long messages = 0;
    const long long clean = steady_traffic({.min_latency = 0.01, .max_latency = 0.01}, messages);
    CHECK(messages > 60000);
    CHECK_MSG(clean == 0, "%lld allocations", clean);
    // With losses and jitter the queues reach new lengths now and then.
    const long long rough = steady_traffic({.min_latency = 0.01, .max_latency = 0.06, .loss = 0.05, .duplicate = 0.02}, messages);
    CHECK_MSG(rough < 40, "%lld allocations for %lld messages", rough, messages);
#endif
}

}  // namespace
