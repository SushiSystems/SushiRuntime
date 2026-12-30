# topology

Hardware discovery, NUMA mapping, thread affinity and the identity of the host.
The module is internal: its headers are for the other modules of the library and are not installed.

The sections below record why the code is the way it is. Each one is named after a header and the
symbol or passage it explains, and that header's file block cites this page.

## affinity.hpp

### pin_current_thread_to_core

pin_current_thread_to_core() uses the OS affinity API (SetThreadGroupAffinity on Windows,
pthread_setaffinity_np on POSIX) to bind the thread so the scheduler never migrates it to a
different core. The check of the id and the log lines are in `source/affinity.cpp`. The OS calls are
in `source/thread_binding_windows.cpp` and `source/thread_binding_posix.cpp`.

The core id counts logical cores from 0. On Windows it runs through the processor groups in
order, so a core above 63 can be named. An id below 0, or at or above the number of logical cores
the OS reports (`GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)` on Windows; the smaller of
`CPU_SETSIZE` and `sysconf(_SC_NPROCESSORS_CONF)` on POSIX), logs one warning and leaves the
thread's affinity as it was. So does an id the OS refuses.

## host_identity.hpp

### host_name and host_operating_system

`host_name()` asks the OS for the machine's name: `gethostname()` on POSIX in
`source/host_identity_posix.cpp`, `GetComputerNameExA(ComputerNameDnsHostname)` on Windows in
`source/host_identity_windows.cpp`. It returns an empty string when the OS gives none.
`host_operating_system()` names the system the library was compiled for. Each adapter file compiles
to nothing on the other platform, so the module lists both. `Runtime::create()` in the `api` module
builds the machine's facts from them.

## host_topology.hpp

`make_host_topology()` builds the machine `RuntimeContext::create_host()` stands for: an
`InMemoryTopologyProvider` that maps every core to NUMA node 0, a `MatrixDistanceModel` of one node at
distance 10, and the host devices, named `host device <i>`. They are CPUs unless the caller passes
another `DeviceKind`, so a test can have a device that answers as a GPU without one. It reads no
hardware.

## topology_provider.hpp

### TopologyProvider

RuntimeContext depends on this interface instead of the concrete hwloc and SYCL machinery, which
makes topology substitutable at construction time. HwlocTopologyProvider does real bare-metal
discovery. RemappingTopologyProvider puts a synthetic NUMA layout over real devices, so multi-node
logic runs on single-node hardware.

### cpu_core_to_numa

The result is indexed by the same logical-core id that thread pinning uses
(pin_current_thread_to_core), so a worker bound to core c has NUMA node result[c]. With the default
settings that is worker i on core i, and under a reserved-core configuration it is worker i on core
(first_core + i). The map enables NUMA-aware, hierarchical work stealing in the scheduler.

The default implementation returns an empty vector, and callers then fall back to a single flat tier
(NUMA-blind stealing). A provider overrides it to supply a real or synthetic map.

## in_memory_topology_provider.hpp

InMemoryTopologyProvider answers `enumerate()` and `cpu_core_to_numa()` from nodes and a core map held
in memory, with no hwloc and no device query, so placement logic is tested on any machine. Its
`failing()` form returns the error it was given. It does not apply the DeviceFilter: every call returns
every stored node.

## device_enumerator.hpp and numa_reader.hpp

`HardwareDiscovery` is built over two ports and holds the decisions alone: the filter, one CPU
per NUMA node, one GPU or accelerator per physical card, the keys and the logical ids.

`DeviceEnumerator::enumerate()` lists every device as a `DeviceDescriptor`, a plain value: its
id in the enumeration, its name, class, fp64 flag, memory, compute units, backend, vendor, UUID and the PCI address text its driver reports.
It returns `ErrorCode::Unsupported` with the device runtime's text when it cannot list them.
No SYCL type is in it, and a `HardwareNode` carries the id and the class, not a SYCL device.
`SYCLDeviceEnumerator` (`sycl_device_enumerator.hpp`) lists every SYCL platform, and
`sycl_devices()` returns the SYCL devices in the same order, so entry i is the device of id i;
it is the one place an id maps back to a SYCL device.
`InMemoryDeviceEnumerator` (`in_memory_device_enumerator.hpp`) returns the list it was built
with, or, built by `failing()`, a fixed error.

`KernelSupport` answers whether the program can launch a kernel on a listed device.
`SYCLKernelSupport` (`sycl_kernel_support.hpp`) asks SYCL, and `InMemoryKernelSupport`
(`in_memory_kernel_support.hpp`) refuses the names it was built with.

`NUMAReader` answers whether it holds a topology, the NUMA node of the first processing unit,
and the PCI address text of the first GPU it lists whose name a device's name holds.
`HwlocNUMAReader` (`hwloc_numa_reader.hpp`) loads the machine's hwloc topology with its I/O
devices; `InMemoryNUMAReader` (`in_memory_numa_reader.hpp`) answers a fixed node and a fixed
list of `ListedGPU`. `HwlocTopologyProvider::enumerate()` builds the SYCL enumerator and the
hwloc reader. `DeviceEnumeratorContract` and `NUMAReaderContract` (`tests/support/`) run small
on the in-memory adapters and medium on the machine.

## matrix_distance_model.hpp

### MatrixDistanceModel

A MatrixDistanceModel holds an explicit N x N SLIT-style matrix to validate multi-node distance and
placement logic deterministically on any machine.

This example has two sockets and a remote hop that costs 21:

```cpp
MatrixDistanceModel model{{{10, 21},
                           {21, 10}}};
```

## topology_view.hpp

### TopologyView

A TopologyView holds two things: the core-to-NUMA map, copied from the provider in the constructor,
and a shared pointer to the distance model. It does not keep the provider, so the map is the one the
provider reported at construction and later changes in the provider do not reach it. The constructor
stops the process through `SR_VERIFY` for a null distance model, as RemappingTopologyProvider does
for a null inner provider and MatrixDistanceModel for a row whose length is not the row count.

RuntimeContext builds the view from the provider and the distance model it was given, or from the
hwloc defaults. The scheduler reads it once, when it builds the steal victim order of each worker:
`core_to_numa()` gives the node of the core a worker is pinned to, and `numa_distance()` sorts the
other workers by distance from that node.

`numa_distance()` forwards both ids to the model without checking them, so an id the model does not
know gets the model's own answer. HwlocDistanceModel answers 10 for two equal ids, whatever its
matrix holds, and 21 for two different ids when either is missing from its matrix.
MatrixDistanceModel answers 10 for equal ids and 21 otherwise only when an id is outside the
matrix; for ids inside it, equal ones included, it returns the matrix entry.

The view has no mutating member. Any thread may read it without a lock, provided the distance model
is itself safe to read concurrently; both models in this module are, because they only read state
set in their constructors.

The header forward-declares TopologyProvider and NUMADistanceModel. A reader of the view therefore
does not include `topology_provider.hpp`, and through it the device discovery types.

## Implementation

Hardware discovery and NUMA mapping. The headers are in `include/SushiRuntime/topology/`.
This page records why the sources behave as they do; the source comments state the invariant
and point here.

### hw_discovery.cpp

#### One CPU per NUMA node

Some backends expose the same physical CPU twice. Under AdaptiveCpp the host CPU appears
both through the OpenCL backend and as the native "OpenMP host device", which also reports a
bogus `global_mem_size`. Discovery keeps at most one CPU per NUMA node, so the scheduler
does not build duplicate queues for one processor. The second CPU seen on a NUMA node is
logged and dropped, and takes no logical id.

#### One device per physical card

A GPU that two backends expose is enumerated twice, and every entry of the device list gets its
own queues, so the second entry would give one physical device two queue sets.
`select_physical_cards()` (`physical_card_selector.hpp`) treats two devices as one card when they
report the same UUID or the same resolved PCI address, and follows a chain of such pairs. It keeps
one device of each card: a native backend over OpenCL, then the lowest backend value, the lowest
name and the lowest position. The others are logged and dropped, and take no logical id. A device
with neither a UUID nor a PCI address is its own card, because nothing tells it apart from a
second physical device. NVIDIA and AMD devices often report no PCI address, so the UUID is the id
that joins them.

#### The device key and the order of the list

Each kept device gets a `DeviceKey` (`modules/foundation/handle`), the name that holds across
runs. `DeviceKeyAssigner` (`device_key_assigner.hpp`) asks one `DeviceKeySource` after another and
takes the first answer: `CUDAUUIDDeviceKeySource`, `HIPUUIDDeviceKeySource` and
`LevelZeroUUIDDeviceKeySource` (`uuid_device_key_source.hpp`) name a device of their backend by
its UUID; `PCIDeviceKeySource` names any device by its PCI address; `OrdinalDeviceKeySource` names
the rest by backend alone. A source reads a `DeviceIdentity` (`device_key_source.hpp`), a plain
value, so a fake topology builds one without SYCL. The SYCL enumerator fills the UUID from the Intel
device-info extension (`SYCL_EXT_INTEL_DEVICE_INFO >= 2`); under AdaptiveCpp it is empty and the
device is named by its PCI address or its ordinal.

Devices that share a backend, an id kind and an id take the ordinals 0, 1, 2 in the sorted order
of their vendor, name, memory size and compute units, never in the order the enumerator listed
them. The input position decides only between devices equal in all four. Discovery then sorts the
cards by key, puts the processors after them and numbers the list from 0. Device 0 is a card wherever
the list holds one, on every toolchain. The logical ids, and the `DeviceIndex` values built from them, do
not change when the selector lists the devices in another order.

#### fp64 is checked at discovery

`require_fp64` is checked while devices are enumerated, not at kernel launch. A
double-precision kernel on a device without fp64 fails inside the driver with a message that
names neither the device nor the aspect. Discovery names the device it dropped and why.

#### Kernels are checked at discovery

A HIP image runs on one AMD ISA, so a program compiled for a Radeon RX 9060 XT holds nothing the GPU
of a Ryzen processor can run. The driver lists both. `require_kernels`, on by default, drops the
second at discovery and logs its name; without it the first kernel placed there fails in the driver.

`SYCLKernelSupport` asks `sycl::is_compatible` about an empty kernel of its own. That settles SPIR-V
and SushiSYCL. DPC++ compares only the maker for CUDA and HIP images, so on those two backends the
empty kernel is launched and waited for. When the library's own kernel does not fit, a device stays
if any kernel of the program does, because a library above may be compiled for more devices.
AdaptiveCpp names no kernels, so there every device stays.

The filter's classes and fp64 are checked first. A device they exclude is never launched on.

#### PCI address resolution

The address of a GPU or accelerator is looked up in three steps.

1. The Intel device-info extension, which covers Intel GPUs and the Codeplay NVIDIA backend.
   The code is guarded on `SYCL_EXT_INTEL_DEVICE_INFO >= 5`, because AdaptiveCpp and other
   SYCL implementations do not expose the aspect; there the enumerator goes straight to the
   vendor string.
2. A regex scan of the vendor string, which catches some Codeplay and NVIDIA combinations.
   These two are the `pci_text` the enumerator reports.
3. When the text is empty, the reader's GPU scan: hwloc's OS devices are matched by GPU name
   and the walk goes up to the PCI object for the bus address. This works for NVIDIA GPUs
   exposed through the CUDA backend; "GTX 1060 = GeForce GTX 1060" is the observed match.

When none of them yields an address, NUMA affinity is estimated and a warning says so.

A string that a source did return but that is not `domain:bus:device.function` in hex goes through
`parse_pci_address()`, which returns nothing and logs one DEBUG with the string and the device
name; the device is then left unmapped by PCI address like one with no source.

### hwloc_topology_provider.cpp

`cpu_core_to_numa()` sizes its map by the highest OS cpu index, so `result[i]` is indexed by
the same logical core id that thread pinning uses.

`HwlocDistanceModel` loads and caches the NUMA distance matrix in its constructor. It is the
single place that touches the hwloc SLIT table, so the expensive topology load happens once
per model instance. Without a SLIT table the model answers with the ACPI defaults: 10 for
the local node and 21 for one remote hop.

### numa_mapper.cpp

hwloc 2.x does not include PCI and I/O devices by default.
`HWLOC_TYPE_FILTER_KEEP_ALL` is required for `hwloc_get_pcidev_by_busid()` to find the GPU.

A GPU or accelerator with a PCI address takes the NUMA node local to its PCI device, and node 0
when hwloc reports no such node or does not know the PCI device. A GPU without a PCI address
takes node 0. Every other device takes the NUMA node covering the process's CPU binding.

### remapping_topology_provider.cpp

The provider spreads the real devices across synthetic NUMA nodes round-robin. The devices
stay real, so queues and kernels still work; only `numa_node_id` is faked.

`cpu_core_to_numa()` overlays the same round-robin layout on the real cores, so hierarchical
work stealing sees several NUMA nodes on single-node hardware. The index is the logical core
id and stays aligned with thread pinning.
