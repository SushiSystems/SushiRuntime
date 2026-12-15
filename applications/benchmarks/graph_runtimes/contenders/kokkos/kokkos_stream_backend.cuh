/**************************************************************************/
/* kokkos_stream_backend.cuh                                              */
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
 * @file kokkos_stream_backend.cuh
 * @brief Declares KokkosStreamBackend, which runs every node of a step as a parallel_for.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <string>

#include <Kokkos_Core.hpp>

namespace GraphRuntimes
{
    /** @brief Runs a step's nodes in build order as parallel_for calls on one Cuda instance. */
    class KokkosStreamBackend
    {
        public:
            /** @brief Names the path in the CSV. */
            static constexpr const char* K_PATH = "stream";

            /** @brief Stands for a dispatched node; the instance orders nodes by dispatch. */
            struct Node
            {

            };

            /** @brief Does nothing: a parallel_for builds nothing ahead of a step. */
            template <class Program>
            [[nodiscard]] bool prepare(const Program&)
            {
                return true;
            }

            /** @brief Dispatches every node of one step of @p program. */
            template <class Program>
            [[nodiscard]] bool run_step(const Program& program)
            {
                program.build(*this);
                return true;
            }

            /** @brief Fences the instance. */
            [[nodiscard]] bool wait()
            {
                instance_.fence();
                return true;
            }

            /** @brief Dispatches @p body over @p count items; the instance already orders it. */
            template <class Body>
            Node add(std::size_t count, const Body& body, const Node*, std::size_t)
            {
                Kokkos::parallel_for(Kokkos::RangePolicy<Kokkos::Cuda>(instance_, 0, count), body);
                return {};
            }

            /** @brief Returns an empty string: Kokkos aborts on a failure. */
            [[nodiscard]] const std::string& failure() const noexcept
            {
                return failure_;
            }

        private:
            Kokkos::Cuda instance_; /**< The default Cuda instance. */
            std::string failure_;   /**< Always empty. */
    };
} // namespace GraphRuntimes
