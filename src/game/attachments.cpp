#include "attachments.hpp"

#include <algorithm>

#include "world.hpp"

bool attach(Rider& rider, const TextId& kind) {
    if (std::ranges::find(rider.attachments, kind) != rider.attachments.end()) {
        return true;
    }
    if (rider.attachments.size() >= MAX_ATTACHMENTS) {
        return false;
    }
    rider.attachments.push_back(kind);
    return true;
}

bool detach(Rider& rider, const TextId& kind) { return std::erase(rider.attachments, kind) > 0; }

void attachUsual(const World& world, Rider& rider) {
    for (const auto& [id, kind] : world.content.attachments.kinds) {
        if (kind.for_everybody) {
            attach(rider, id);
        }
    }
}
