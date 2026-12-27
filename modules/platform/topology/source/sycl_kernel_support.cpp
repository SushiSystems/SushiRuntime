/**************************************************************************/
/* sycl_kernel_support.cpp                                                */
/**************************************************************************/
/*                          This file is part of:                         */
/*                              SushiRuntime                              */
/*              https://github.com/SushiSystems/SushiRuntime              */
/*                         https://sushisystems.io                        */
/**************************************************************************/
/* Copyright (c) 2026-present Mustafa Garip & Sushi Systems               */
/*                                                                        */
/* Licensed under the Apache License, Version 2.0 (the "License"); you    */
/* may not use this file except in compliance with the License. You may   */
/* obtain a copy of the License at                                        */
/*                                                                        */
/*     https://www.apache.org/licenses/LICENSE-2.0                        */
/*                                                                        */
/* Unless required by applicable law or agreed to in writing, software    */
/* distributed under the License is distributed on an "AS IS" BASIS,      */
/* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or        */
/* implied. See the License for the specific language governing           */
/* permissions and limitations under the License.                         */
/**************************************************************************/

/**
 * @file sycl_kernel_support.cpp
 * @brief Defines SYCLKernelSupport and the empty kernel it launches.
 * @author Mustafa Garip
 * @see modules/platform/topology/README.md
 */

#include <SushiRuntime/topology/sycl_kernel_support.hpp>

#include <algorithm>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/sycl/kernel_id_extension.hpp>
#include <SushiRuntime/topology/sycl_device_enumerator.hpp>
#include <SushiRuntime/topology/topology_log_category.hpp>

namespace SushiRuntime
{
    namespace Internal::Topology
    {
        /** @brief Names the empty kernel. */
        class KernelSupportProbe;

        namespace
        {
            /** @brief Returns whether an empty kernel launches on a device and ends. */
            bool launches(const sycl::device& device)
            {
                bool failed = false;
                try
                {
                    sycl::queue queue(
                        device,
                        [&failed](const sycl::exception_list& errors) { failed = errors.size() != 0; },
                        sycl::property::queue::in_order());
                    queue.single_task<KernelSupportProbe>([] {});
                    queue.wait_and_throw();
                }
                catch (const sycl::exception& error)
                {
                    SR_LOG_DEBUG(K_TOPOLOGY_LOG_CATEGORY, "An empty kernel did not launch: {}",
                                 error.what());
                    return false;
                }
                return !failed;
            }

#if SR_HAS_KERNEL_IDS
            /** @brief Returns whether any kernel of the program, of whichever library, fits a device. */
            bool some_kernel_fits(const sycl::device& device)
            {
                const std::vector<sycl::kernel_id> kernels = sycl::get_kernel_ids();
                return std::any_of(kernels.begin(), kernels.end(),
                                   [&device](const sycl::kernel_id& kernel)
                                   { return sycl::is_compatible({kernel}, device); });
            }
#endif
        } // namespace

        bool SYCLKernelSupport::runs_kernels(const DeviceDescriptor& device)
        {
#if SR_HAS_KERNEL_IDS
            const std::vector<sycl::device> devices = sycl_devices();
            if (device.id >= devices.size())
                return false;
            const sycl::device& target = devices[device.id];
            if (!sycl::is_compatible<KernelSupportProbe>(target))
                return some_kernel_fits(target);
            // SYCL matches an image with these two by the maker and leaves the architecture out.
            if (device.backend == DeviceBackend::CUDA || device.backend == DeviceBackend::HIP)
                return launches(target);
            return true;
#else
            static_cast<void>(device);
            static_cast<void>(&launches);
            return true;
#endif
        }
    } // namespace Internal::Topology
} // namespace SushiRuntime
