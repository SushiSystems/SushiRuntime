# link_security

The module makes a link between a master and a worker secure, without a socket or a thread: the two
state machines that prove the cluster's secret, the keys they derive, the cipher that seals every
later frame, and the choice of the connection that gives up its place. It is an internal module: its
headers reach the modules that name it and the tests, and are never installed. It is built with the
distributed layer, under `SR_ENABLE_DISTRIBUTED`, and every name it declares is in
`SushiRuntime::Distributed`.

It depends on `core`, `transport` and `wire`: a state machine takes and makes frames and names the
`PeerRefusal` it ends with. The primitives below it name `core` alone.
[A page of the design](../../../docs/design/LAYERED_EXECUTION/LINK_SECURITY.md) says why the link is
shaped this way.

## Public entry points

| Header | Holds |
| --- | --- |
| `link_handshake.hpp` | `LinkHandshake`, `HandshakeStep`, `HandshakeState`, `DirectionKeys` |
| `master_handshake.hpp` | `MasterHandshake` |
| `worker_handshake.hpp` | `WorkerHandshake` |
| `handshake_key.hpp` | `HandshakeKey`, `HandshakeKeySource`, `draw_handshake_key()` |
| `link_keys.hpp` | `derive_link_keys()`, `LinkKeys`, `HandshakeProof` |
| `frame_encoder.hpp` | `FrameEncoder` |
| `frame_decoder.hpp` | `FrameDecoder` |
| `frame_sealer.hpp` | `FrameSealer` |
| `frame_opener.hpp` | `FrameOpener` |
| `unproved_places.hpp` | `place_to_give_up()` |
| `random_octets.hpp` | `draw_random_octets()` |
| `x25519.hpp` | `x25519()`, `x25519_public_key()`, `x25519_shared_value()`, `X25519Point`, `X25519Secret` |
| `chacha20_poly1305.hpp` | `seal_in_place()`, `open_in_place()` |
| `chacha20.hpp` | `chacha20_block()`, `apply_chacha20()`, `CipherKey`, `CipherNonce` |
| `poly1305.hpp` | `Poly1305`, `CipherTag` |
| `hkdf_sha256.hpp` | `hkdf_extract()`, `hkdf_expand()` |
| `hmac_sha256.hpp` | `HmacSha256` |
| `sha256.hpp` | `Sha256`, `Sha256Digest`, `sha256()` |
| `secret_bytes.hpp` | `equal_in_constant_time()`, `wipe_bytes()` |
| `secret_array.hpp` | `SecretArray` |
| `octet_conversion.hpp` | `to_wire()` and `to_octets()`, between the bytes of a frame's field and the octets a hash takes |

## The handshake

`LinkHandshake` is one side's part of steps 1 to 3 on bytes alone. Whoever holds the socket calls
`open()` first, asks `wanted()` how many bytes to read next, hands them to `take()` in pieces of any
size, sends the `reply` of each `HandshakeStep`, and closes the connection when the state is `Refused`
or its own limit passes. `wanted()` never counts a byte behind the handshake, so the frames that
follow stay in the socket for the connection that takes over.

| Side | `open()` replies | Takes | Answers |
| --- | --- | --- | --- |
| `WorkerHandshake` | `HELLO` with the worker's public key | `CHALLENGE` | `PROOF`, and is `Proven`, when the master's proof holds; nothing, and is `Refused`, when it does not |
| `MasterHandshake` | nothing | `HELLO`, then `PROOF` | `CHALLENGE` to `HELLO`; to `PROOF` nothing, and is `Proven` or `Refused` |

Each step has one type and one length, and both are checked on the 12 bytes of the header, before a
byte of the payload is asked for. A handshake that fails ends with one of these causes:

| Cause | When |
| --- | --- |
| `VersionMismatch` | The header is one of another protocol version; the master answers it with `REJECT(version)` |
| `NotAHandshake` | Any other header or bytes, or a public key that agrees with no other key |
| `WrongProof` | The other end's proof does not hold |
| `NoKey` | The platform gave no random octets for this side's key |

Each side draws a key pair of its own for the connection, the worker in `open()` and the master when
a whole `HELLO` has arrived, so a connection that sends none costs the master no key. The pair comes
from the `HandshakeKeySource` given to the constructor, which is `draw_handshake_key()` unless a test
gives a fixed one.

`derive_link_keys()` turns the secret, the value both key pairs share and the two public keys into two
proofs and two keys, one of each for either direction. The private halves are wiped with the
handshake, so the keys of a closed connection cannot be found again from the secret. With an empty
secret both sides prove that they hold none, and the step that ends the handshake carries no keys.

## Sealed frames

`FrameEncoder` and `FrameDecoder` turn a frame into the bytes of a connection and back. Built with
the `DirectionKeys` of a handshake they seal and open every frame, and built with none they pass
the payload as it is. The header stays readable and its length counts the payload without the tag,
so `FrameDecoder::body_bytes()` says how many bytes follow. A header the protocol does not have is a
`MalformedFrame` loss, and a frame that does not open is a `BadSeal` loss.

`FrameSealer` and `FrameOpener` each hold one key and the number of the next frame, which is the
cipher's nonce and is never sent. The tag covers the header and the encrypted payload. The first
frame that arrives changed, out of its turn or a second time does not open, and whoever holds the
decoder ends the connection there.

## The primitives

The five algorithms are written here and pinned to the vectors their standards publish: SHA-256
(FIPS 180-4), HMAC-SHA256 (RFC 4231), HKDF-SHA256 (RFC 5869), ChaCha20-Poly1305 (RFC 8439) and X25519
(RFC 7748). None of them has a branch or an index that depends on a secret, and tags and proofs are
compared with `equal_in_constant_time()`. A `SecretArray` holds each key and wipes itself when it is
destroyed.

`apply_chacha20()` computes four blocks side by side in the compiler's vector type, 16 bytes wide,
which every CPU the project builds for has. `Poly1305` keeps its number in limbs of 26 bits, so each
product fits in 64 bits. `x25519()` keeps its numbers in 16 limbs of 16 bits, so a sum of 16 products
fits in 64 bits too, and climbs one rung of the ladder for each bit of the key whatever the bit is.
`x25519_shared_value()` returns nothing for the few points that give zero with every key.

`draw_random_octets()` reads `std::random_device`, the operating system's source on the platforms the
project builds for, and returns `Unsupported` when there is none.

## unproved_places.hpp

`place_to_give_up()` chooses which unproved connection a full set closes for one that has arrived:
the oldest connection of the address that holds the most, the newcomer counted. The caller lists the
addresses from the oldest connection to the newest, so between two addresses with as many places the
one that comes first in the list gives up its place.
