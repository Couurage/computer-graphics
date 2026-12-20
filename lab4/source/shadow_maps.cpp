#include "shadow_maps.hpp"
#include <stdexcept>

namespace {
using graphics::internal::context;

void check(VkResult result, const char* message) {
    if (result != VK_SUCCESS) throw std::runtime_error(message);
}

VkFormat shadowFormat() {
    constexpr auto required = VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT |
                              VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT |
                              VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT;
    for (auto format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
        VkFormatProperties3 features{VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3};
        VkFormatProperties2 properties{VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, &features};
        vkGetPhysicalDeviceFormatProperties2(context.physical_device, format, &properties);
        if ((features.optimalTilingFeatures & required) == required) return format;
    }
    throw std::runtime_error("No sampleable Vulkan depth format for shadow maps");
}

void transition(VkCommandBuffer commands, const ShadowMaps& shadows, bool writing) {
    std::array<VkImageMemoryBarrier, 2> barriers{};
    constexpr VkImageLayout attachment = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    constexpr VkImageLayout sampled = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    constexpr VkPipelineStageFlags tests =
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    for (size_t index = 0; index < barriers.size(); ++index) {
        auto& barrier = barriers[index];
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.srcAccessMask = writing ? (shadows.ready ? VK_ACCESS_SHADER_READ_BIT : 0)
                                        : VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        barrier.dstAccessMask = writing ? (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                           VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT)
                                        : VK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout = writing ? (shadows.ready ? sampled : VK_IMAGE_LAYOUT_UNDEFINED)
                                    : attachment;
        barrier.newLayout = writing ? attachment : sampled;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = shadows.maps[index].image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    }
    const VkPipelineStageFlags before = shadows.ready ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
                                                     : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    vkCmdPipelineBarrier(commands, writing ? before : tests,
        writing ? tests : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
        static_cast<uint32_t>(barriers.size()), barriers.data());
}
}

void createShadowMaps(ShadowMaps& shadows) {
    shadows.format = shadowFormat();
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = shadows.format;
    image.extent = {ShadowMaps::resolution, ShadowMaps::resolution, 1};
    image.mipLevels = image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

    for (auto& map : shadows.maps) {
        check(vmaCreateImage(context.allocator, &image, &memory, &map.image, &map.allocation, nullptr),
              "Cannot allocate shadow map");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = map.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = shadows.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(context.device, &view, nullptr, &map.view), "Cannot create shadow map view");
    }

    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    sampler.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    sampler.compareEnable = VK_TRUE;
    sampler.compareOp = VK_COMPARE_OP_LESS;
    check(vkCreateSampler(context.device, &sampler, nullptr, &shadows.sampler), "Cannot create shadow sampler");
}

void destroyShadowMaps(ShadowMaps& shadows) {
    vkDestroySampler(context.device, shadows.sampler, nullptr);
    for (auto& map : shadows.maps) {
        vkDestroyImageView(context.device, map.view, nullptr);
        if (map.image) vmaDestroyImage(context.allocator, map.image, map.allocation);
    }
    shadows = {};
}

void prepareShadowMaps(VkCommandBuffer commands, ShadowMaps& shadows) {
    transition(commands, shadows, true);
}

void publishShadowMaps(VkCommandBuffer commands, ShadowMaps& shadows) {
    transition(commands, shadows, false);
    shadows.ready = true;
}

void beginShadowPass(VkCommandBuffer commands, const ShadowMap& map) {
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depth.imageView = map.view;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depth.clearValue.depthStencil = {1.0f, 0};

    VkRenderingInfo pass{VK_STRUCTURE_TYPE_RENDERING_INFO};
    pass.renderArea.extent = {ShadowMaps::resolution, ShadowMaps::resolution};
    pass.layerCount = 1;
    pass.pDepthAttachment = &depth;
    vkCmdBeginRendering(commands, &pass);
    const VkViewport viewport{0, 0, ShadowMaps::resolution, ShadowMaps::resolution, 0, 1};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &pass.renderArea);
}
