#ifndef APPLICATION_H
#define APPLICATION_H

#define VK_NO_PROTOTYPES
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>
#include <shaderc/shaderc.hpp>

#include <cstdint>
#include <vector>
#include <string>
#include <array>
#include <limits>

struct SDL_Window;
struct VmaAllocator_T;
using VmaAllocator = struct VmaAllocator_T*;
struct VmaAllocation_T;
using VmaAllocation = struct VmaAllocation_T*;

struct FrameResources
{
    VkCommandPool commandPool = nullptr;
    VkCommandBuffer commandBuffer = nullptr;
    VkSemaphore imageAcquiredSemaphore = nullptr;
};

class Application
{
public:

    bool initialize();
    void run();
    void shutdown();

private:

    static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(
        VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
        VkDebugUtilsMessageTypeFlagsEXT messageType,
        const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
        void* pUserData
    );

    void showError(const std::string& errorMessage) const;
    bool initializeVulkan();
    bool createVulkanInstance();
    bool createSurface();
    VkPhysicalDevice findPhysicalDevice();
    bool findGraphicsQueue();
    bool createDevice(VkPhysicalDevice physicalDevice);
    bool initializeVMA();
    bool createSwapchain(std::uint32_t width, std::uint32_t height);
    void destroySwapchain();
    VkShaderModule createShaderModule(const std::string& filename, shaderc_shader_kind kind) const;
    bool createShaders();
    VkPipeline createGraphicsPipeline();
    bool createSyncResources();
    bool createCommandBuffers();
    void render();

    static constexpr std::uint32_t vulkanVersion_{VK_API_VERSION_1_4};
    static constexpr std::uint32_t maxFramesInFlight_{2};
    static constexpr VkFormat swapchainFormat_{VK_FORMAT_B8G8R8A8_SRGB};
    static constexpr VkFormat depthFormat_{VK_FORMAT_D32_SFLOAT};

    SDL_Window* window_ = nullptr;
    std::uint32_t width_ = 800;
    std::uint32_t height_ = 800;
    std::uint64_t frameIndex_ = 0;
    std::uint64_t nextSignalValue_ = maxFramesInFlight_ + 1;
    bool isRunning_ = false;

    // Vulkan core
    VkInstance vulkanInstance_ = nullptr;
    VkPhysicalDevice physicalDevice_ = nullptr;
    VkDevice device_ = nullptr;
    VkSurfaceKHR surface_ = nullptr;
    VmaAllocator vmaAllocator_ = nullptr;

    // Queue
    std::uint32_t gfxQueueFamIdx_ = std::numeric_limits<std::uint32_t>::max();
    VkQueue gfxQueue_ = nullptr;

    // swapchain related
    VkSwapchainKHR swapchain_ = nullptr;
    std::vector<VkImage> swapchainImages_;
    std::vector<VkImageView> swapchainImageViews_;
    std::vector<VkSemaphore> renderCompleteSemaphores_;
    std::uint32_t swapchainWidth_ = 0;
    std::uint32_t swapchainHeight_ = 0;
    bool requireSwapchainRecreate_ = false;

    VkImage depthImage_ = nullptr;
    VkImageView depthImageView_ = nullptr;
    VmaAllocation depthImageAllocation_ = nullptr;

    // Shaders
    VkShaderModule vertShader_ = nullptr;
    VkShaderModule fragShader_ = nullptr;

    // Graphics Pipeline
    VkPipelineLayout pipelineLayout_ = nullptr;
    VkPipeline pipeline_ = nullptr;

    // Frame and synchronization
    VkSemaphore timelineSemaphore_ = nullptr;
    std::array<FrameResources, maxFramesInFlight_> frameResources_; 
};

#endif