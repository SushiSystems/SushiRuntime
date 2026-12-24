/**************************************************************************/
/* directory_planned_node_factory.cpp                                     */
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
 * @file directory_planned_node_factory.cpp
 * @brief Implements DirectoryPlannedNodeFactory.
 * @see modules/engine/coherence/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/coherence/directory_planned_node_factory.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
#include <SushiRuntime/sycl/event_wait.hpp>
#include <SushiRuntime/task/handle_location.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief Returns the address of handle's instance on space, or null when it has none. */
            void* instance_on(const Memory::ResidencyReader& directory, GlobalHandle handle,
                              MemorySpaceID space) noexcept
            {
                const ResolveOutcome outcome = directory.resolve(handle, space);
                return outcome.status == HandleStatus::Ok ? outcome.address : nullptr;
            }

            /** @brief Holds the two roles of the directory a planned node runs through. */
            struct DirectoryPorts
            {
                const Memory::ResidencyReader* reader; /**< Resolves instances and reads their kind. */
                Memory::ResidencyWriter* writer;       /**< Records and drops instances and locks coherence maps. */
            };

            /** @brief Returns the device a step's node runs on: the device of its space, else 0. */
            std::size_t device_of_step(const PlannedStep& step) noexcept
            {
                const std::optional<std::size_t> device = Graph::device_of_space(step.space);
                if (device)
                    return *device;
                const std::optional<std::size_t> source = Graph::device_of_space(step.source);
                return step.kind == PlannedStepKind::Copy && source ? *source : 0;
            }

            /** @brief Waits for dependencies, and returns what the wait throws as an error. */
            [[nodiscard]] Result<void> wait_for(const std::vector<sycl::event>& dependencies)
            {
                return Internal::SYCL::translate_exceptions([&dependencies]()
                {
                    Internal::SYCL::wait(dependencies);
                });
            }

            /** @brief Makes the instance step names, unless the directory holds one already. */
            [[nodiscard]] Result<sycl::event> allocate_instance(const DirectoryPorts& directory,
                                                                InstanceAllocator& allocator,
                                                                const PlannedStep& step,
                                                                const std::vector<sycl::event>& dependencies)
            {
                const Result<void> waited = wait_for(dependencies);
                if (!waited)
                    return make_error(Error{waited.error()});
                if (instance_on(*directory.reader, step.handle, step.space) != nullptr)
                    return sycl::event{};
                void* address = nullptr;
                const Result<void> allocated = Internal::SYCL::translate_exceptions([&]()
                {
                    address = allocator.allocate(step.space, step.end, step.alignment);
                });
                if (!allocated)
                    return make_error(Error{allocated.error()});
                if (address == nullptr)
                    return make_error(Error{ErrorCode::AllocationFailed,
                                            "coherence.allocate: the space refused the instance."});
                if (directory.writer->set_instance(step.handle, step.space, address, allocator.kind_of(step.space)) !=
                    HandleStatus::Ok)
                {
                    allocator.release(step.space, address);
                    return make_error(Error{ErrorCode::InvalidState,
                                            "coherence.allocate: the residency directory refused the new instance."});
                }
                return sycl::event{};
            }

            /** @brief Starts the copy step names and returns its event; the map is recorded by the copy's record node. */
            [[nodiscard]] Result<sycl::event> copy_instance(const Memory::ResidencyReader& directory,
                                                            TransferPath& path, const PlannedStep& step,
                                                            const std::vector<sycl::event>& dependencies)
            {
                const auto* const from =
                    static_cast<const unsigned char*>(instance_on(directory, step.handle, step.source));
                auto* const to = static_cast<unsigned char*>(instance_on(directory, step.handle, step.space));
                if (from == nullptr || to == nullptr)
                    return make_error(Error{ErrorCode::InvalidState,
                                            "coherence.copy: an instance the plan copies between is missing."});
                const TransferRequest request{step.source, step.space, from + step.begin, to + step.begin,
                                              step.end - step.begin};
                return path.copy(request, dependencies);
            }

            /** @brief Records the copy step names on the map of its buffer. */
            [[nodiscard]] Result<sycl::event> record_copy(Memory::ResidencyWriter& directory, const PlannedStep& step,
                                                          const std::vector<sycl::event>& dependencies)
            {
                const Result<void> waited = wait_for(dependencies);
                if (!waited)
                    return make_error(Error{waited.error()});
                if (Memory::LockedCoherence map = directory.coherence(step.handle))
                    map->record_copy(step.begin, step.end, step.space);
                return sycl::event{};
            }

            /** @brief Drops the instance step names and frees what was allocated here. */
            [[nodiscard]] Result<sycl::event> free_instance(const DirectoryPorts& directory,
                                                            InstanceAllocator& allocator, const PlannedStep& step,
                                                            const std::vector<sycl::event>& dependencies)
            {
                const Result<void> waited = wait_for(dependencies);
                if (!waited)
                    return make_error(Error{waited.error()});
                void* const address = instance_on(*directory.reader, step.handle, step.space);
                if (address == nullptr)
                    return sycl::event{};
                // An instance with no kind, such as a file range, was not allocated here.
                const bool allocated = directory.reader->instance_kind(step.handle, step.space).has_value();
                static_cast<void>(directory.writer->drop_instance(step.handle, step.space));
                if (allocated)
                    allocator.release(step.space, address);
                if (Memory::LockedCoherence map = directory.writer->coherence(step.handle))
                    map->drop_space(step.space);
                return sycl::event{};
            }

            /** @brief Applies effect to the map of its buffer under the map's lock. */
            void apply_effect(Memory::ResidencyWriter& directory, const PlannedEffect& effect)
            {
                Memory::LockedCoherence map = directory.coherence(effect.handle);
                if (map == nullptr)
                    return;
                switch (effect.kind)
                {
                    case PlannedEffectKind::Hold:  map.enter_run(); break;
                    case PlannedEffectKind::Write: map->record_write(effect.begin, effect.end, effect.space); break;
                    case PlannedEffectKind::Leave: map.leave_run(); break;
                }
            }

            /** @brief Returns the label a planned effect node of kind carries. */
            const char* label_of(PlannedEffectKind kind) noexcept
            {
                switch (kind)
                {
                    case PlannedEffectKind::Hold:  return "coherence.hold";
                    case PlannedEffectKind::Write: return "coherence.write";
                    case PlannedEffectKind::Leave: return "coherence.leave";
                }
                return "coherence.effect";
            }

            /** @brief Returns the label a planned node of kind carries. */
            const char* label_of(PlannedStepKind kind) noexcept
            {
                switch (kind)
                {
                    case PlannedStepKind::Allocate: return "coherence.allocate";
                    case PlannedStepKind::Copy:     return "coherence.copy";
                    case PlannedStepKind::Free:     return "coherence.free";
                }
                return "coherence.step";
            }
        } // namespace

        DirectoryPlannedNodeFactory::DirectoryPlannedNodeFactory(const Memory::ResidencyReader& reader,
                                                                 Memory::ResidencyWriter& writer,
                                                                 std::shared_ptr<InstanceAllocator> allocator,
                                                                 std::vector<TransferPath*> paths)
            : reader_(&reader), writer_(&writer), allocator_(std::move(allocator)), paths_(std::move(paths))
        {

        }

        Result<sushi_ptr<Graph::Node>> DirectoryPlannedNodeFactory::make(const PlannedStep& step)
        {
            if (step.kind == PlannedStepKind::Copy && step.path >= paths_.size())
                return make_error(Error{ErrorCode::InvalidArgument,
                                        "a planned copy names a transfer path the factory does not hold."});

            sushi_ptr<Graph::Node> node = make_sushi<Graph::Node>();
            node->metadata.name = label_of(step.kind);
            node->mode = Graph::Node::ExecutionMode::Host;
            const BufferRegion range(step.handle, step.begin, step.end - step.begin);
            node->io_writes_.push_back(range);
            if (step.kind == PlannedStepKind::Copy)
                node->io_reads_.push_back(range);

            // The step names its device; the dispatch does not place it again.
            node->cached_queue_index_ = static_cast<int>(device_of_step(step));
            node->locality_checked_ = true;

            const DirectoryPorts directory{reader_, writer_};
            const std::shared_ptr<InstanceAllocator> allocator = allocator_;
            switch (step.kind)
            {
                case PlannedStepKind::Allocate:
                    node->checked_host_work = [directory, allocator, step](
                                                  sycl::queue&, const std::vector<sycl::event>& dependencies)
                    {
                        return allocate_instance(directory, *allocator, step, dependencies);
                    };
                    break;

                case PlannedStepKind::Copy:
                {
                    TransferPath* const path = paths_[step.path];
                    const Memory::ResidencyReader* const reader = reader_;
                    node->checked_host_work = [reader, path, step](sycl::queue&,
                                                                   const std::vector<sycl::event>& dependencies)
                    {
                        return copy_instance(*reader, *path, step, dependencies);
                    };
                    break;
                }

                case PlannedStepKind::Free:
                    node->checked_host_work = [directory, allocator, step](
                                                  sycl::queue&, const std::vector<sycl::event>& dependencies)
                    {
                        return free_instance(directory, *allocator, step, dependencies);
                    };
                    break;
            }
            return node;
        }

        Result<sushi_ptr<Graph::Node>> DirectoryPlannedNodeFactory::make_copy_record(const PlannedStep& step)
        {
            if (step.kind != PlannedStepKind::Copy)
                return make_error(Error{ErrorCode::InvalidArgument,
                                        "only a planned copy has a record node."});

            sushi_ptr<Graph::Node> node = make_sushi<Graph::Node>();
            node->metadata.name = "coherence.copied";
            node->mode = Graph::Node::ExecutionMode::Host;
            // The map is host state; the node runs beside its copy and is not placed again.
            node->cached_queue_index_ = static_cast<int>(device_of_step(step));
            node->locality_checked_ = true;

            Memory::ResidencyWriter* const writer = writer_;
            node->checked_host_work = [writer, step](sycl::queue&, const std::vector<sycl::event>& dependencies)
            {
                return record_copy(*writer, step, dependencies);
            };
            return node;
        }

        Result<sushi_ptr<Graph::Node>> DirectoryPlannedNodeFactory::make_effect(const PlannedEffect& effect)
        {
            sushi_ptr<Graph::Node> node = make_sushi<Graph::Node>();
            node->metadata.name = label_of(effect.kind);
            node->mode = Graph::Node::ExecutionMode::Host;
            // The map is host state; the node needs no device and is not placed again.
            node->cached_queue_index_ = 0;
            node->locality_checked_ = true;
            // A hold is taken and released on every outcome of the run, so a failed run holds nothing.
            node->runs_on_abort = effect.kind != PlannedEffectKind::Write;

            Memory::ResidencyWriter* const writer = writer_;
            node->checked_host_work = [writer, effect](sycl::queue&, const std::vector<sycl::event>& dependencies)
                -> Result<sycl::event>
            {
                const Result<void> waited = wait_for(dependencies);
                if (!waited && effect.kind == PlannedEffectKind::Write)
                    return make_error(Error{waited.error()});
                apply_effect(*writer, effect);
                if (!waited)
                    return make_error(Error{waited.error()});
                return sycl::event{};
            };
            return node;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
