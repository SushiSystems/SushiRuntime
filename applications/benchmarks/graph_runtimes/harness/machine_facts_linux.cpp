/**************************************************************************/
/* machine_facts_linux.cpp                                                */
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
 * @file machine_facts_linux.cpp
 * @brief Reads the machine's facts on Linux from /proc and uname.
 * @author Mustafa Garip
 */

#include "machine_facts.hpp"

#include <fstream>
#include <string>
#include <thread>

#include <sys/utsname.h>

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Returns the first "model name" of /proc/cpuinfo, or "unknown". */
        std::string processor()
        {
            std::ifstream cpuinfo("/proc/cpuinfo");
            std::string line;
            while (std::getline(cpuinfo, line))
            {
                if (line.rfind("model name", 0) != 0)
                    continue;
                const std::size_t colon = line.find(':');
                if (colon != std::string::npos && colon + 2 <= line.size())
                    return line.substr(colon + 2);
            }
            return "unknown";
        }

        /** @brief Names the kernel by its system name and release. */
        std::string operating_system()
        {
            utsname name = {};
            if (uname(&name) != 0)
                return "unknown";
            return std::string(name.sysname) + " " + name.release;
        }
    } // namespace

    MachineFacts read_machine_facts()
    {
        MachineFacts facts;
        facts.operating_system = operating_system();
        facts.processor = processor();
        facts.logical_processors = std::to_string(std::thread::hardware_concurrency());
        facts.gpu_scheduling = "n/a";
        facts.driver_model = "n/a";
        facts.power_scheme = "n/a";
        return facts;
    }
} // namespace GraphRuntimes
