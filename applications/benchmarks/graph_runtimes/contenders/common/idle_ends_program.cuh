/**************************************************************************/
/* idle_ends_program.cuh                                                  */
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
 * @file idle_ends_program.cuh
 * @brief Declares IdleEndsProgram, a workload program between two kernels that do nothing.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace GraphRuntimes
{
    /** @brief Does nothing with its index. */
    struct IdleBody
    {
            /** @brief Returns at once. */
            __host__ __device__ void operator()(std::size_t) const noexcept
            {
            }
    };

    /**
     * @brief Hands a program's nodes on to @p Builder after an idle kernel, and closes them with
     *        another: the graph has one root and one sink whatever the program builds.
     */
    template <class Builder>
    class IdleEndsBuilder
    {
        public:
            /** @brief Names a node as the builder underneath does. */
            using Node = typename Builder::Node;

            /** @brief Adds the idle kernel every root of the program follows. */
            explicit IdleEndsBuilder(Builder& builder)
                : builder_(builder), first_(builder.add(1, IdleBody{}, nullptr, 0))
            {
            }

            /**
             * @brief Adds a node of the program after the @p after_count nodes, or the idle one.
             */
            template <class Body>
            Node add(std::size_t count, const Body& body, const Node* after,
                     std::size_t after_count)
            {
                if (after_count == 0)
                {
                    sinks_.push_back(builder_.add(count, body, &first_, 1));
                    return sinks_.back();
                }
                const Node node = builder_.add(count, body, after, after_count);
                const Node* const end = after + after_count;
                sinks_.erase(std::remove_if(sinks_.begin(), sinks_.end(),
                                            [after, end](const Node& sink)
                                            {
                                                return std::find(after, end, sink) != end;
                                            }),
                             sinks_.end());
                sinks_.push_back(node);
                return node;
            }

            /** @brief Adds the idle kernel after every node no other node follows. */
            void close()
            {
                builder_.add(1, IdleBody{}, sinks_.data(), sinks_.size());
            }

        private:
            Builder& builder_;        /**< Adds the nodes. */
            Node first_;              /**< The idle kernel the roots follow. */
            std::vector<Node> sinks_; /**< The nodes nothing follows yet. */
    };

    /** @brief Builds @p Program's step between two idle kernels. */
    template <class Program>
    class IdleEndsProgram
    {
        public:
            /** @brief Reads the step of @p program, which outlives this. */
            explicit IdleEndsProgram(const Program& program) noexcept : program_(program)
            {
            }

            /** @brief Builds the step and its two idle kernels into @p builder. */
            template <class Builder>
            void build(Builder& builder) const
            {
                IdleEndsBuilder<Builder> between(builder);
                program_.build(between);
                between.close();
            }

        private:
            const Program& program_; /**< The step built. */
    };
} // namespace GraphRuntimes
