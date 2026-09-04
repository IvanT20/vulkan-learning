#include <SDL3/SDL_vulkan.h>
#include <SDL3/SDL.h>
#define VOLK_IMPLEMENTATION
#include <Volk/volk.h>
#define VMA_IMPLEMENTATION
#include <vma/vk_mem_alloc.h>

#include <iostream>
#include <algorithm>

#include "application.hpp"
#include "utils.hpp"

bool Application::initialize()
{
    if (SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
        window_ = SDL_CreateWindow("Vulkan Learning", width_, height_, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);

        if (!window_)
        {
            showError("Error creating window");
            return false;
        }

        if (!initializeVulkan())
        {
            return false;
        }
    }
    else
    {
        showError("Unable to initialize SDL3");
        return false;
    }

    return true;
}

void Application::run()
{
    isRunning_ = true;

    while (isRunning_)
    {
        SDL_Event event{};

        while (SDL_PollEvent(&event))
        {
            if (event.type == SDL_EVENT_QUIT)
            {
                isRunning_ = false;
                break;
            }
            else if (event.type == SDL_EVENT_WINDOW_RESIZED)
            {
                width_ = event.window.data1;
                height_ = event.window.data2;
                break;
            }
        }
            
        render();
    }
}

void Application::shutdown()
{   
    vkDeviceWaitIdle(device_);

    if (timelineSemaphore_)
    {
        vkDestroySemaphore(device_, timelineSemaphore_, nullptr);
    }

    for (FrameResources& resource : frameResources_)
    {
        vkDestroySemaphore(device_, resource.imageAcquiredSemaphore, nullptr);
        vkDestroyCommandPool(device_, resource.commandPool, nullptr);
    }
    
    if (pipelineLayout_)
    {
        vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
    }

    if (pipeline_)
    {
        vkDestroyPipeline(device_, pipeline_, nullptr);
    }

    if (vertShader_)
    {
        vkDestroyShaderModule(device_, vertShader_, nullptr);
    }

    if (fragShader_)
    {
        vkDestroyShaderModule(device_, fragShader_, nullptr);
    }

    destroySwapchain();

    if (vmaAllocator_)
    {
        vmaDestroyAllocator(vmaAllocator_);
    }

    if (surface_)
    {
        vkDestroySurfaceKHR(vulkanInstance_, surface_, nullptr);
    }

    if (device_)
    {
        vkDestroyDevice(device_, nullptr);
    }

    if (vulkanInstance_)
    {
        vkDestroyInstance(vulkanInstance_, nullptr);
    }

    volkFinalize();

    if (window_)
    {
        SDL_DestroyWindow(window_);
    }

    SDL_Quit();
}

VKAPI_ATTR VkBool32 VKAPI_CALL Application::debugCallback(
        VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
        VkDebugUtilsMessageTypeFlagsEXT messageType,
        const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
        void* pUserData
    )
{
    if (messageSeverity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
    {
        std::cerr << "Validation Layer: " << pCallbackData->pMessage;
    }

    return false;
}


void Application::showError(const std::string& errorMessage) const
{
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error", errorMessage.c_str(), window_);
}


bool Application::initializeVulkan()
{
    if (!createVulkanInstance())
    {
        showError("Couldn't create a vulkan instance");
        return false;
    }

    if (!createSurface())
    {
        showError("Couldn't create window surface");
        return false;
    }

    if (physicalDevice_ = findPhysicalDevice(); !physicalDevice_)
    {
        showError("Unable to find an appropriate physical device");
        return false;
    }

    if (!findGraphicsQueue())
    {
        showError("Unable to find a compatible graphics queue");
        return false;
    }

    if (!createDevice(physicalDevice_))
    {
        showError("Couldn't create the logical GPU device");
        return false;
    }

    if (!initializeVMA())
    {
        showError("Unable to create Vulkan Memory Allocator");
        return false;
    }

    if (!createSwapchain(width_, height_))
    {
        showError("Unable to create swapchain");
        return false;
    }

    if (!createShaders())
    {
        showError("Error creating shader modules");
        return false;
    }

    if (pipeline_ = createGraphicsPipeline(); !pipeline_)
    {
        showError("Unable to initialize graphics pipeline");
        return false;
    }

    if (!createSyncResources())
    {
        showError("Unable to create the sync related resources");
        return false;
    }

    if (!createCommandBuffers())
    {
        showError("Couldn't create command buffer objects");
        return false;
    }

    return true;
}

bool Application::createVulkanInstance()
{
    if (volkInitialize() != VK_SUCCESS)
    {
        showError("Error initializing Volk");
        return false;
    }

    VkApplicationInfo appInfo
    {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "My first Triangle",
        .apiVersion = vulkanVersion_
    };

    std::uint32_t instExtCount = 0;
    const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&instExtCount);
    std::vector<const char*> requestedExtensions{VK_EXT_DEBUG_UTILS_EXTENSION_NAME};

    for (int i = 0; i < instExtCount; ++i)
    {
        requestedExtensions.push_back(extensions[i]);
    }

    std::vector<const char*> requestedLayers{"VK_LAYER_KHRONOS_validation"};

    VkDebugUtilsMessengerCreateInfoEXT debugInfo
    {
        .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
        .messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT,
        .pfnUserCallback = debugCallback
    };

    VkInstanceCreateInfo instCreateInfo
    {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pNext = &debugInfo,
        .pApplicationInfo = &appInfo,
        .enabledLayerCount = static_cast<std::uint32_t>(requestedLayers.size()),
        .ppEnabledLayerNames = requestedLayers.data(),
        .enabledExtensionCount = static_cast<std::uint32_t>(requestedExtensions.size()),
        .ppEnabledExtensionNames = requestedExtensions.data()
    };

    if (vkCreateInstance(&instCreateInfo, nullptr, &vulkanInstance_) != VK_SUCCESS)
    {
        return false;
    }

    volkLoadInstance(vulkanInstance_);
    return true;
}

bool Application::createSurface()
{
    return SDL_Vulkan_CreateSurface(window_, vulkanInstance_, nullptr, &surface_);
}

VkPhysicalDevice Application::findPhysicalDevice()
{
    std::uint32_t physDeviceCount = 0;
    vkEnumeratePhysicalDevices(vulkanInstance_, &physDeviceCount, nullptr);
    std::vector<VkPhysicalDevice> physicalDevices(physDeviceCount);
    vkEnumeratePhysicalDevices(vulkanInstance_, &physDeviceCount, physicalDevices.data());

    VkPhysicalDevice physicalDevice = nullptr;

    if (!physDeviceCount)
    {
        showError("Unable to find physical device");
        return nullptr;
    }

    physicalDevice = physicalDevices[0];

    for (auto& pDev : physicalDevices)
    {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(pDev, &props);

        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
        {
            physicalDevice = pDev;
            break;
        }
    }

    std::uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface_, &formatCount, nullptr);
    std::vector<VkSurfaceFormatKHR> surfaceFormats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface_, &formatCount, surfaceFormats.data());

    bool formatSupported = false;

    for (const VkSurfaceFormatKHR& surfaceFormat : surfaceFormats)
    {
        if (surfaceFormat.format == swapchainFormat_)
        {
            formatSupported = true;
            break;
        }
    }

    if (!formatSupported)
    {
        showError("Requested swapchain format is not supported by the surface");
        return nullptr;
    }

    return physicalDevice;
}

bool Application::findGraphicsQueue()
{
    std::uint32_t queueFamCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties2(physicalDevice_, &queueFamCount, nullptr);
    std::vector<VkQueueFamilyProperties2> queueFamProps(queueFamCount, {.sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2});
    vkGetPhysicalDeviceQueueFamilyProperties2(physicalDevice_, &queueFamCount, queueFamProps.data());

    for (int i = 0; i < queueFamProps.size(); ++i)
    {
        VkBool32 hasPresentSupport = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice_, i, surface_, &hasPresentSupport);
        const auto& props = queueFamProps[i];

        if (props.queueFamilyProperties.queueFlags & VK_QUEUE_GRAPHICS_BIT && hasPresentSupport)
        {
            gfxQueueFamIdx_ = i;
            return true;
        }
    }

    return false;
}

bool Application::createDevice(VkPhysicalDevice physicalDevice)
{
    VkPhysicalDeviceVulkan14Features supportedFeatures14{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES, .pNext = nullptr};
    VkPhysicalDeviceVulkan13Features supportedFeatures13{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = &supportedFeatures14};
    VkPhysicalDeviceVulkan12Features supportedFeatures12{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &supportedFeatures13};
    VkPhysicalDeviceFeatures2 supportedFeatures{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &supportedFeatures12};
    vkGetPhysicalDeviceFeatures2(physicalDevice_, &supportedFeatures);

    if (!supportedFeatures13.dynamicRendering || !supportedFeatures13.synchronization2 || !supportedFeatures12.timelineSemaphore)
    {
        showError("Physical Device doesn't meet feature requirements");
        return false;
    }

    VkPhysicalDeviceVulkan14Features features14{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES, .pNext = nullptr};
    VkPhysicalDeviceVulkan13Features features13{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = &features14, .synchronization2 = VK_TRUE, .dynamicRendering = VK_TRUE};
    VkPhysicalDeviceVulkan12Features features12{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &features13, .timelineSemaphore = VK_TRUE};
    VkPhysicalDeviceFeatures2 features{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &features12};

    std::vector<float> queuePriorities{1.0f};
    VkDeviceQueueCreateInfo gfxQueueInfo
    {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = gfxQueueFamIdx_,
        .queueCount = 1,
        .pQueuePriorities = queuePriorities.data()
    };

    const std::vector<const char*> deviceExtensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    VkDeviceCreateInfo devCreateInfo
    {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &features,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &gfxQueueInfo,
        .enabledExtensionCount = static_cast<std::uint32_t>(deviceExtensions.size()),
        .ppEnabledExtensionNames = deviceExtensions.data(),
        .pEnabledFeatures = nullptr     // Note to self: Modern Vulkan suggests using the .pNext to chain features instead of using pEnabledFeatures
    };

    if (vkCreateDevice(physicalDevice_, &devCreateInfo, nullptr, &device_) != VK_SUCCESS)
    {
        return false;
    }

    vkGetDeviceQueue(device_, gfxQueueFamIdx_, 0, &gfxQueue_);

    if (!gfxQueue_)
    {
        showError("Couldn't get the graphics queue");
        return false;
    }

    return true;
}

bool Application::initializeVMA()
{
    VmaVulkanFunctions vmaFuncInfos{};
    VmaAllocatorCreateInfo vmaAllocInfo
    {
        .flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT,
        .physicalDevice = physicalDevice_,
        .device = device_,
        .pVulkanFunctions = &vmaFuncInfos,
        .instance = vulkanInstance_,
        .vulkanApiVersion = vulkanVersion_
    };

    vmaImportVulkanFunctionsFromVolk(&vmaAllocInfo, &vmaFuncInfos);

    if (vmaCreateAllocator(&vmaAllocInfo, &vmaAllocator_) != VK_SUCCESS)
    {
        return false;
    }

    return true;
}

bool Application::createSwapchain(std::uint32_t width, std::uint32_t height)
{
    swapchainWidth_ = width;
    swapchainHeight_ = height;

    VkSurfaceCapabilitiesKHR surfaceCaps{};

    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice_, surface_, &surfaceCaps) != VK_SUCCESS)
    {
        showError("Couldn't get the surface capabiltiies");
        return false;
    }

    std::uint32_t requestedImageCount = std::max(2u, surfaceCaps.minImageCount);

    if (surfaceCaps.maxImageCount > 0)
    {
        requestedImageCount = std::min(requestedImageCount, surfaceCaps.maxImageCount);
    }

    VkSwapchainCreateInfoKHR swapchainCreateInfo
    {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surface_,
        .minImageCount = requestedImageCount,
        .imageFormat = swapchainFormat_,
        .imageColorSpace = VK_COLORSPACE_SRGB_NONLINEAR_KHR,
        .imageExtent{swapchainWidth_, swapchainHeight_},
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .preTransform = surfaceCaps.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR
    };

    if (vkCreateSwapchainKHR(device_, &swapchainCreateInfo, nullptr, &swapchain_) != VK_SUCCESS)
    {
        showError("Error creating swapchain");
        return false;
    }

    std::uint32_t imageCount = 0;
    vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, nullptr);
    swapchainImages_.resize(imageCount);
    vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, swapchainImages_.data());
    swapchainImageViews_.resize(imageCount);

    for (auto i{0uz}; i < swapchainImages_.size(); ++i)
    {
        VkImageViewCreateInfo imageViewInfo
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = swapchainImages_[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = swapchainFormat_,
            .subresourceRange
            {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1
            }
        };

        if (vkCreateImageView(device_, &imageViewInfo, nullptr, &swapchainImageViews_[i]) != VK_SUCCESS)
        {
            showError("Error creating swapchain image view");
            return false;
        }
    }

    renderCompleteSemaphores_.resize(swapchainImages_.size());

    // Semaphores are used to signal render completion
    for (VkSemaphore& semaphore : renderCompleteSemaphores_)
    {
        VkSemaphoreCreateInfo semaphoreInfo{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};

        if (vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &semaphore) != VK_SUCCESS)
        {
            showError("Error creating the render-complete semaphore");
            return false;
        }
    }

    // Create depth image
    VkImageCreateInfo depthCreateInfo
    {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = depthFormat_,
        .extent{swapchainWidth_, swapchainHeight_, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };

    VmaAllocationCreateInfo allocInfo
    {
        .flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO
    };

    if (vmaCreateImage(vmaAllocator_, &depthCreateInfo, &allocInfo, &depthImage_, &depthImageAllocation_, nullptr) != VK_SUCCESS)
    {
        showError("Error allocating depth image");
        return false;
    }

    VkImageViewCreateInfo depthImageViewInfo
    {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = depthImage_,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = depthFormat_,
        .subresourceRange{.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT, .levelCount = 1, .layerCount = 1}
    };

    if (vkCreateImageView(device_, &depthImageViewInfo, nullptr, &depthImageView_) != VK_SUCCESS)
    {
        showError("Error creating depth image view");
        return false;
    }

    return true;
}

void Application::destroySwapchain()
{
    for (VkImageView swapchainImageView : swapchainImageViews_)
    {
        vkDestroyImageView(device_, swapchainImageView, nullptr);
    }

    swapchainImageViews_.clear();

    for (VkSemaphore& semaphore : renderCompleteSemaphores_)
    {
        vkDestroySemaphore(device_, semaphore, nullptr);
    }

    renderCompleteSemaphores_.clear();

    if (swapchain_)
    {
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = nullptr;
    }

    if (depthImageView_)
    {
        vkDestroyImageView(device_, depthImageView_, nullptr);
        vmaDestroyImage(vmaAllocator_, depthImage_, depthImageAllocation_);
        depthImageView_ = nullptr;
    }
}

VkShaderModule Application::createShaderModule(const std::string& filename, shaderc_shader_kind kind) const
{
    const std::string shaderPath = std::string(SDL_GetBasePath()) + "shaders/" + filename;
    const std::string src = readTextFile(shaderPath);

    if (src.empty())
    {
        showError("Specified shader file doesn't exist: " + shaderPath);
        return nullptr;
    }

    std::cout << "Compiling Shader: " << shaderPath << '\n';
    shaderc::Compiler compiler;
    shaderc::CompileOptions opts;
    opts.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_4);
    opts.SetTargetSpirv(shaderc_spirv_version_1_6);
    opts.SetOptimizationLevel(shaderc_optimization_level_performance);
    shaderc::CompilationResult result = compiler.CompileGlslToSpv(src, kind, filename.c_str(), opts);

    if (result.GetCompilationStatus() != shaderc_compilation_status_success)
    {
        std::cerr << "Shader Compiliation Error: " << result.GetErrorMessage() << '\n';
        return nullptr;
    }

    const std::size_t shaderSize = (result.cend() - result.cbegin()) * sizeof(std::uint32_t);

    VkShaderModuleCreateInfo moduleCreateInfo
    {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = shaderSize,
        .pCode = result.begin()
    };

    VkShaderModule shaderModule = nullptr;

    if (vkCreateShaderModule(device_, &moduleCreateInfo, nullptr, &shaderModule) != VK_SUCCESS)
    {
        showError("Error creating shader module");
        return nullptr;
    }

    return shaderModule;
}

bool Application::createShaders()
{
    if (vertShader_ = createShaderModule("shader.vert", shaderc_vertex_shader); !vertShader_)
    {
        return false;
    }

    if (fragShader_ = createShaderModule("shader.frag", shaderc_fragment_shader); !fragShader_)
    {
        return false;
    }

    return true;
}

VkPipeline Application::createGraphicsPipeline()
{
    VkPipelineLayoutCreateInfo pipelineLayoutInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 0,
        .pushConstantRangeCount = 0
    };

    if (vkCreatePipelineLayout(device_, &pipelineLayoutInfo, nullptr, &pipelineLayout_) != VK_SUCCESS)
    {
        showError("Unable to create pipeline layout");
        return nullptr;
    }

    const char* entryPoint = "main";
    std::vector<VkPipelineShaderStageCreateInfo> shaderStages
    {
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_VERTEX_BIT,
            .module = vertShader_,
            .pName = entryPoint
        },
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = fragShader_,
            .pName = entryPoint
        }
    };

    VkPipelineVertexInputStateCreateInfo vertInputInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO
    };

    VkPipelineInputAssemblyStateCreateInfo inputAssemblyInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST
    };

    VkPipelineDepthStencilStateCreateInfo depthStencilInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = VK_TRUE,
        .depthWriteEnable = VK_TRUE,
        .depthCompareOp = VK_COMPARE_OP_LESS,
        .stencilTestEnable = VK_TRUE
    };

    VkPipelineViewportStateCreateInfo viewportInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .pViewports = nullptr,
        .scissorCount = 1,
        .pScissors = nullptr
    };
    
    VkPipelineRasterizationStateCreateInfo rasterInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_BACK_BIT,
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .lineWidth = 1.0f
    };

    //  No multisampling 
    VkPipelineMultisampleStateCreateInfo multisampleInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT
    };

    VkPipelineColorBlendAttachmentState attachState
    {
        .blendEnable = VK_FALSE,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
    };

    VkPipelineColorBlendStateCreateInfo blendInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &attachState
    };

    std::vector<VkDynamicState> dynamicState{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicStateInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = static_cast<std::uint32_t>(dynamicState.size()),
        .pDynamicStates = dynamicState.data()
    };

    // For Dynamic Rendering 
    VkPipelineRenderingCreateInfo renderInfo
    {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount = 1,
        .pColorAttachmentFormats = &swapchainFormat_,
        .depthAttachmentFormat = depthFormat_
    };

    VkGraphicsPipelineCreateInfo pipelineInfo
    {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = &renderInfo,
        .stageCount = static_cast<std::uint32_t>(shaderStages.size()),
        .pStages = shaderStages.data(),
        .pVertexInputState = &vertInputInfo,
        .pInputAssemblyState = &inputAssemblyInfo,
        .pViewportState = &viewportInfo,
        .pRasterizationState = &rasterInfo,
        .pMultisampleState = &multisampleInfo,
        .pDepthStencilState = &depthStencilInfo,
        .pColorBlendState = &blendInfo,
        .pDynamicState = &dynamicStateInfo,
        .layout = pipelineLayout_,
        .renderPass = VK_NULL_HANDLE
    };

    VkPipeline pipeline;

    if (vkCreateGraphicsPipelines(device_, nullptr, 1, &pipelineInfo, nullptr, &pipeline) != VK_SUCCESS)
    {
        showError("Unable to create graphics pipeline");
        return nullptr;
    }
    
    return pipeline;
}

bool Application::createSyncResources()
{
    VkSemaphoreTypeCreateInfo semaphoreTypeInfo
    {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE,
        .initialValue = maxFramesInFlight_
    };

    VkSemaphoreCreateInfo semaphoreInfo
    {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
        .pNext = &semaphoreTypeInfo
    };

    if (vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &timelineSemaphore_) != VK_SUCCESS)
    {
        showError("Unable to create timeline semaphore");
        return false;
    }

    for (FrameResources& resource : frameResources_)
    {
        VkSemaphoreCreateInfo binarySemaphoreInfo
        {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO
        };

        if (vkCreateSemaphore(device_, &binarySemaphoreInfo, nullptr, &resource.imageAcquiredSemaphore) != VK_SUCCESS)
        {
            showError("Error creating the per-frame image-acquire semaphore");
            return false;
        }
    }

    return true;
}

bool Application::createCommandBuffers()
{
    for (FrameResources& res : frameResources_)
    {
        VkCommandPoolCreateInfo poolInfo
        {
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .queueFamilyIndex = gfxQueueFamIdx_
        };

        if (vkCreateCommandPool(device_, &poolInfo, nullptr, &res.commandPool) != VK_SUCCESS)
        {
            showError("Unable to create command buffer pool");
            return false;
        }

        VkCommandBufferAllocateInfo cmdAllocInfo
        {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = res.commandPool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1
        };

        if (vkAllocateCommandBuffers(device_, &cmdAllocInfo, &res.commandBuffer) != VK_SUCCESS)
        {
            showError("Unable to allocate command buffer");
            return false;
        }
    }

    return true;
}

void Application::render()
{
    if (requireSwapchainRecreate_)
    {
        vkDeviceWaitIdle(device_);
        destroySwapchain();
        createSwapchain(width_, height_);
        requireSwapchainRecreate_ = false;
    }

    const std::uint32_t frameResIndex = frameIndex_++ % maxFramesInFlight_;
    const std::uint64_t signalValue = nextSignalValue_++;
    const std::uint64_t waitValue = signalValue - maxFramesInFlight_;

    VkSemaphoreWaitInfo waitInfo
    {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
        .semaphoreCount = 1,
        .pSemaphores = &timelineSemaphore_,
        .pValues = &waitValue
    };

    vkWaitSemaphores(device_, &waitInfo, std::numeric_limits<std::uint64_t>::max());

    FrameResources& resource = frameResources_[frameResIndex];
    vkResetCommandPool(device_, resource.commandPool, 0);

    VkSemaphore imageAcquireSemaphore = frameResources_[frameResIndex].imageAcquiredSemaphore;

    std::uint32_t imageIndex = 0;
    VkResult acquireResult = vkAcquireNextImageKHR(device_, swapchain_, std::numeric_limits<std::uint64_t>::max(), imageAcquireSemaphore, VK_NULL_HANDLE, &imageIndex);

    if (acquireResult == VK_ERROR_OUT_OF_DATE_KHR)
    {
        requireSwapchainRecreate_ = true;
        return;
    }
    else if (acquireResult == VK_SUBOPTIMAL_KHR)
    {
        requireSwapchainRecreate_ = true;
    }

    VkCommandBufferBeginInfo cmdBeginInfo
    {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };

    vkBeginCommandBuffer(resource.commandBuffer, &cmdBeginInfo);

    std::vector<VkImageMemoryBarrier2> layoutBarriers
    {
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = 0,
            .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .image = swapchainImages_[imageIndex],
            .subresourceRange
            {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1
            }
        },
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT,
            .srcAccessMask = 0,
            .dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
            .dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
            .image = depthImage_,
            .subresourceRange
            {
                .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1,
            }
        }
    };

    VkDependencyInfo depInfo
    {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = static_cast<std::uint32_t>(layoutBarriers.size()),
        .pImageMemoryBarriers = layoutBarriers.data()
    };

    vkCmdPipelineBarrier2(resource.commandBuffer, &depInfo);
    
    VkRenderingAttachmentInfo colourAttachInfo
    {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = swapchainImageViews_[imageIndex],
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue{.color{0.01f, 0.01f, 0.01f, 1}}
    };

    VkRenderingAttachmentInfo depthAttachInfo
    {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = depthImageView_,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .clearValue{.depthStencil{1.0f, 0}}
    };

    VkRenderingInfo renderingInfo
    {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea
        {
            .offset{.x = 0, .y = 0},
            .extent{.width = swapchainWidth_, .height = swapchainHeight_}
        },
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colourAttachInfo,
        .pDepthAttachment = &depthAttachInfo
    };

    vkCmdBeginRendering(resource.commandBuffer, &renderingInfo);

    {
        VkViewport viewport
        {
            .x = 0,
            .y = 0,
            .width = static_cast<float>(swapchainWidth_),
            .height = static_cast<float>(swapchainHeight_),
        };

        vkCmdSetViewport(resource.commandBuffer, 0, 1, &viewport);

        VkRect2D scissor
        {
            .offset{.x = 0, .y = 0},
            .extent{.width = swapchainWidth_, .height = swapchainHeight_}
        };

        vkCmdSetScissor(resource.commandBuffer, 0, 1, &scissor);
        vkCmdBindPipeline(resource.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
        vkCmdDraw(resource.commandBuffer, 3, 1, 0, 0);
    }

    vkCmdEndRendering(resource.commandBuffer);

    VkImageMemoryBarrier2 presentLayoutBarrier
    {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_NONE,
        .dstAccessMask = 0,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        .image = swapchainImages_[imageIndex],
        .subresourceRange
        {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        }
    };

    VkDependencyInfo presentDepInfo
    {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &presentLayoutBarrier
    };

    vkCmdPipelineBarrier2(resource.commandBuffer, &presentDepInfo);
    vkEndCommandBuffer(resource.commandBuffer);

    VkSemaphoreSubmitInfo imageAcquireWaitInfo
    {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = imageAcquireSemaphore,
        .stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
    };

    std::vector<VkSemaphoreSubmitInfo> semaphoreSignals
    {
        {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
            .semaphore = renderCompleteSemaphores_[imageIndex],
            .stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT
        },
        {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
            .semaphore = timelineSemaphore_,
            .value = signalValue,
            .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT
        }
    };

    VkCommandBufferSubmitInfo cmdSubmitInfo
    {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = resource.commandBuffer
    };

    VkSubmitInfo2 submitInfo
    {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .waitSemaphoreInfoCount = 1,
        .pWaitSemaphoreInfos = &imageAcquireWaitInfo, 
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &cmdSubmitInfo,
        .signalSemaphoreInfoCount = static_cast<std::uint32_t>(semaphoreSignals.size()),
        .pSignalSemaphoreInfos = semaphoreSignals.data()
    };

    vkQueueSubmit2(gfxQueue_, 1, &submitInfo, VK_NULL_HANDLE);

    VkPresentInfoKHR presentInfo
    {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &renderCompleteSemaphores_[imageIndex],
        .swapchainCount = 1,
        .pSwapchains = &swapchain_,
        .pImageIndices = &imageIndex,
        .pResults = nullptr
    };

    vkQueuePresentKHR(gfxQueue_, &presentInfo);
}