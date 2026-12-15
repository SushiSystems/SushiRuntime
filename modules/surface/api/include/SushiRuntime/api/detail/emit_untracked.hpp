/**************************************************************************/
/* emit_untracked.hpp                                                     */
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
 * @file emit_untracked.hpp
 * @brief Declares the descriptions of the launches that name no region.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#pragma once

#include <cstddef>
#include <type_traits>
#include <utility>

#include <sycl/sycl.hpp>

#include <SushiRuntime/api/detail/emit_launch.hpp>
#include <SushiRuntime/api/detail/node_description.hpp>
#include <SushiRuntime/core/capture_fingerprint.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /**
         * @brief Describes a launch that names no region and runs on one device.
         * @tparam Launch std::size_t, Extent<N> or NdRange<N>.
         * @param device Index of the device the node is placed on.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        template <class Launch, class F>
        NodeDescription untracked_launch_node(Launch launch, std::size_t device, F&& kernel)
        {
            NodeDescription description;
            description.submit_form = SubmitForm::Fixed;
            description.kind = NodeKind::Untracked;
            description.device = device;
            description.width = launch_count(launch);
            std::decay_t<F> body(std::forward<F>(kernel));
            description.host_form = host_form_of(launch, body);
            auto group = [kernel = std::move(body), launch](sycl::handler& h)
            {
                submit_launch(h, launch, kernel);
            };
            description.fingerprint = CaptureFingerprint::of<decltype(group)>(group);
            description.work = CommandGroupWork(std::move(group));
            return description;
        }

        /**
         * @brief Describes a region-less launch that drives the handler itself.
         * @param device Index of the device the node is placed on.
         */
        template <class F>
        NodeDescription untracked_range_node(std::size_t n, std::size_t device, F&& kernel)
        {
            NodeDescription description;
            description.submit_form = SubmitForm::Fixed;
            description.kind = NodeKind::Untracked;
            description.device = device;
            description.width = n;
            description.work = CommandGroupWork(
                [kernel = std::forward<F>(kernel), n](sycl::handler& h)
                {
                    kernel(std::size_t{0}, n, h);
                });
            return description;
        }

        /**
         * @brief Describes a raw command group with no region.
         * @param device Index of the device the node is placed on.
         */
        template <class F>
        NodeDescription untracked_raw_node(std::size_t device, F&& kernel)
        {
            NodeDescription description;
            description.submit_form = SubmitForm::Fixed;
            description.kind = NodeKind::Untracked;
            description.device = device;
            description.work = CommandGroupWork(std::forward<F>(kernel));
            return description;
        }
    } // namespace Detail
} // namespace SushiRuntime
