#pragma once

#include <array>
#include "graphics_internal.hpp"
#include "scene.hpp"

struct ShadowMap {
    VkImage image{};
    VkImageView view{};
    VmaAllocation allocation{};
};

struct ShadowMaps {
    static constexpr uint32_t resolution = 2048;
    static constexpr size_t sun = 0;
    static constexpr size_t spot = 1;

    std::array<ShadowMap, 2> maps{};
    VkSampler sampler{};
    VkFormat format = VK_FORMAT_UNDEFINED;
    bool ready = false;
};

void createShadowMaps(ShadowMaps& shadows);
void destroyShadowMaps(ShadowMaps& shadows);
void prepareShadowMaps(VkCommandBuffer commands, ShadowMaps& shadows);
void publishShadowMaps(VkCommandBuffer commands, ShadowMaps& shadows);
void beginShadowPass(VkCommandBuffer commands, const ShadowMap& map);
