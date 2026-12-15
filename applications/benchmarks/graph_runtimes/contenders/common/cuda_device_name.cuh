/**************************************************************************/
/* cuda_device_name.cuh                                                   */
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
 * @file cuda_device_name.cuh
 * @brief Declares cuda_device_name(), which names the device every contender's rows run on.
 * @author Mustafa Garip
 */

#pragma once

#include <string>

#include <cuda_runtime_api.h>

namespace GraphRuntimes
{
    /** @brief Names CUDA device 0 and the CUDA driver's version, such as "... driver CUDA 13.5". */
    inline std::string cuda_device_name()
    {
        cudaDeviceProp properties = {};
        if (cudaGetDeviceProperties(&properties, 0) != cudaSuccess)
            return "no CUDA device";
        int driver = 0;
        if (cudaDriverGetVersion(&driver) != cudaSuccess)
            return properties.name;
        return std::string(properties.name) + " driver CUDA " + std::to_string(driver / 1000) +
               "." + std::to_string(driver % 1000 / 10);
    }
} // namespace GraphRuntimes
