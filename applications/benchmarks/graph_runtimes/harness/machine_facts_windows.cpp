/**************************************************************************/
/* machine_facts_windows.cpp                                              */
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
 * @file machine_facts_windows.cpp
 * @brief Reads the machine's facts on Windows from the registry and the system information.
 * @author Mustafa Garip
 */

#include "machine_facts.hpp"

#include <cstdint>
#include <cstdio>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Names a fact neither the registry nor nvidia-smi gives. */
        constexpr const char* K_UNKNOWN = "unknown";

        /**
         * @brief Returns a string value under HKEY_LOCAL_MACHINE without trailing spaces, or
         *        K_UNKNOWN when absent.
         */
        std::string read_string(const char* key, const char* value)
        {
            char buffer[512] = {};
            DWORD size = sizeof(buffer);
            const LSTATUS status = RegGetValueA(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ,
                                                nullptr, buffer, &size);
            if (status != ERROR_SUCCESS)
                return K_UNKNOWN;
            std::string text(buffer);
            text.erase(text.find_last_not_of(' ') + 1);
            return text;
        }

        /** @brief Reads a DWORD under HKEY_LOCAL_MACHINE into @p out; false when absent. */
        bool read_dword(const char* key, const char* value, std::uint32_t& out)
        {
            DWORD data = 0;
            DWORD size = sizeof(data);
            const LSTATUS status = RegGetValueA(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_DWORD,
                                                nullptr, &data, &size);
            if (status != ERROR_SUCCESS)
                return false;
            out = static_cast<std::uint32_t>(data);
            return true;
        }

        /** @brief Names the hardware-accelerated GPU scheduling mode HwSchMode holds. */
        std::string gpu_scheduling()
        {
            std::uint32_t mode = 0;
            if (!read_dword("SYSTEM\\CurrentControlSet\\Control\\GraphicsDrivers", "HwSchMode",
                            mode))
                return "default";
            return mode == 2 ? "on" : (mode == 1 ? "off" : "mode " + std::to_string(mode));
        }

        /**
         * @brief Names the driver model of each GPU nvidia-smi lists, WDDM, TCC or MCDM, or
         *        K_UNKNOWN when it cannot be asked.
         */
        std::string driver_model()
        {
            FILE* const pipe = _popen(
                "nvidia-smi --query-gpu=driver_model.current --format=csv,noheader 2>NUL", "r");
            if (pipe == nullptr)
                return K_UNKNOWN;
            std::string models;
            char line[128] = {};
            while (std::fgets(line, sizeof(line), pipe) != nullptr)
            {
                std::string model(line);
                model.erase(model.find_last_not_of(" \r\n") + 1);
                if (model.empty())
                    continue;
                models += models.empty() ? model : " " + model;
            }
            const int status = _pclose(pipe);
            return (status != 0 || models.empty()) ? K_UNKNOWN : models;
        }

        /** @brief Names the operating system by its product name and build number. */
        std::string operating_system()
        {
            const char* key = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
            return read_string(key, "ProductName") + " build " +
                   read_string(key, "CurrentBuildNumber");
        }
    } // namespace

    MachineFacts read_machine_facts()
    {
        MachineFacts facts;
        facts.operating_system = operating_system();
        facts.processor = read_string("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                                      "ProcessorNameString");
        SYSTEM_INFO info = {};
        GetSystemInfo(&info);
        facts.logical_processors = std::to_string(info.dwNumberOfProcessors);
        facts.gpu_scheduling = gpu_scheduling();
        facts.driver_model = driver_model();
        facts.power_scheme = read_string(
            "SYSTEM\\CurrentControlSet\\Control\\Power\\User\\PowerSchemes", "ActivePowerScheme");
        return facts;
    }
} // namespace GraphRuntimes
