// Compiled pipelines, kept in the data folder from one run to the next.
#pragma once
#include <vulkan/vulkan.h>

// Loads the file, if there is one that serves. Without a data folder nothing is kept.
void pipeline_cache_open(VkDevice device);
void pipeline_cache_close(VkDevice device);
VkPipelineCache pipeline_cache();
void pipeline_cache_added();
// Saves in another thread once a while has passed without new pipelines. Cheap: call it per frame.
void pipeline_cache_save_if_idle();
