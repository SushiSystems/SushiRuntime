# link_security tests

The tests of the `link_security` module, mirroring `modules/extension/link_security/`.
`tests/extension/link_security/CMakeLists.txt` builds them into `sr_link_security_test_objects`, linked into `sr_extension_tests`. `sr test`
runs them with the rest; `sr run sr_extension_tests -- --gtest_filter='<pattern>'` runs one
program alone.

The tests need no hardware and no network. The primitives are pinned to the vectors their standards
publish, the keys of a connection to an independent implementation, and the two state machines run
against each other in memory. How a whole link behaves over TCP is tested in
[`distributed`](../distributed/README.md).

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## handshake_example.hpp

The file holds the one example the tests of the handshake share: a secret (bytes 0 to 31), a key pair
for each side and the value the two share. The pairs and the value were computed by a Python model of
RFC 7748 that gives that document's own vectors, and each run uses the same ones, so it checks the same
bytes. `always()` is a source that hands out one key pair, and `never()` one that has none.

## whole_handshake.hpp

`shake_hands()` runs both sides of a handshake against each other, frame by frame, in reads of any size,
and returns the last step of each.

## benchmark_link_security.cpp

`sr bench` runs it as `sr_link_security_benchmarks`. Each case takes 3 untimed and 15 timed samples on one
thread and prints one `SR_MEASUREMENT` line for each end of the connection.

| Benchmark | What it measures |
| --- | --- |
| `Benchmark_LinkSecurity.FrameThroughput` | MiB a second that `FrameEncoder` seals and `FrameDecoder` opens, in frames of 256 KiB and of 1 MiB. A sample moves 32 MiB, and the payload is compared with the original after the last one. |
| `Benchmark_LinkSecurity.Handshake` | Microseconds each side of a handshake works, its key pair included. A sample is 16 handshakes, all of which end as `Proven`. |

## test_sha256.cpp

The expected digests are the literal values of the FIPS 180-4 example messages: the empty string,
"abc", the 448-bit and the 896-bit message, and one million times 'a'. None is computed by the
test. Every test is small.

| Test | What it proves |
| --- | --- |
| `Small_Sha256Test.Sha256Fips180Vectors` | `sha256()` of each example message equals the published digest. |
| `PiecewiseUpdateMatchesOneShot` | The million bytes fed in pieces of 127, which never line up with the 64-byte block, hash to the digest of the whole message. |
| `FinishResetsTheHashForANewMessage` | After `finish()` the same object hashes "abc" to the digest of a fresh object. |

## test_hmac_sha256.cpp

| Test | What it proves |
| --- | --- |
| `Small_HmacSha256Test.HmacRfc4231Vectors` | Test cases 1, 2, 3, 4, 6 and 7 of RFC 4231. Case 5 truncates the code to 128 bits, which the handshake never does. Cases 6 and 7 use a 131-byte key, longer than a block, so they cover the path that hashes the key first. |

## test_hkdf_sha256.cpp

The rows are test cases 1 to 3 of RFC 5869, the ones over SHA-256.

| Test | What it proves |
| --- | --- |
| `Small_HkdfSha256Test.HkdfExtractReturnsThePublishedKey` | The extraction of each case returns the published pseudorandom key, with a salt and without one. |
| `Small_HkdfSha256Test.HkdfExpandFillsThePublishedOutput` | The expansion fills outputs of 42 and 82 bytes, which end inside a block, with the published bytes. |

## test_chacha20.cpp

| Test | What it proves |
| --- | --- |
| `Small_ChaCha20.ChaCha20BlockReturnsThePublishedBlock` | One block of the key stream equals the example of RFC 8439, section 2.3.2. |
| `Small_ChaCha20.ApplyChaCha20ReturnsThePublishedCipherText` | The example text of section 2.4.2 encrypts to the published bytes. |
| `Small_ChaCha20Size.ApplyChaCha20XorsWithTheBlocksInOrder` | A message of zeros becomes the key stream that `chacha20_block()` gives block by block, for sizes on both sides of a block and of the four blocks computed together. |

## test_poly1305.cpp

| Test | What it proves |
| --- | --- |
| `Small_Poly1305Test.Poly1305ReturnsThePublishedTag` | The example of RFC 8439, section 2.5.2, and cases 7 to 11 of its appendix A.3, which reach a sum at the modulus, at 2^128 and in the last reduction. |
| `Small_Poly1305Piece.Poly1305TakesAMessageInPieces` | A message fed in pieces has the tag of the whole message. |
| `Small_Poly1305Padding.PadBlockAppendsZerosToTheNextWholeBlock` | `pad_block()` gives the tag that zeros up to the next whole block give. |

## test_chacha20_poly1305.cpp

The message, the readable bytes, the key and the nonce are the example of RFC 8439, section 2.8.2.

| Test | What it proves |
| --- | --- |
| `Small_ChaCha20Poly1305.SealInPlaceReturnsThePublishedValues`, `OpenInPlaceReturnsThePublishedMessage` | Sealing gives the published cipher text and tag, and opening those gives the text. |
| `Small_ChaCha20Poly1305.OpenInPlaceLeavesAMessageWithAChangedTagAsItWas` | A changed tag is refused before a byte is decrypted. |
| `Small_ChaCha20Poly1305.OpenInPlaceRefusesAChangedMessage`, `OpenInPlaceRefusesChangedReadableBytes`, `OpenInPlaceRefusesAnotherNonce` | One changed bit of the message or of the readable bytes is refused, and so is a message sealed under another nonce. |
| `Small_ChaCha20Poly1305.OpenInPlaceRefusesAMovedBoundary` | A byte moved from the readable bytes to the message is refused, because the tag covers both lengths. |

## test_secret_bytes.cpp and test_secret_array.cpp

| Test | What it proves |
| --- | --- |
| `Small_SecretBytes.EqualInConstantTimeAcceptsEqualRanges`, `EqualInConstantTimeAcceptsTwoEmptyRanges` | Ranges with the same bytes are equal, and so are two of no bytes. |
| `Small_SecretBytes.EqualInConstantTimeRefusesRangesOfDifferentLengths` | The beginning of a range is not equal to the range. |
| `Small_SecretBytesPosition.EqualInConstantTimeSeesTheByte` | The comparison finds a change of one bit in each of 32 bytes. No test measures its time. |
| `Small_SecretBytes.WipeBytesZeroesTheBytesAndStopsAtTheirEnd` | A wipe zeroes the bytes it was given and none behind them. |
| `Small_SecretArray.ASecretArrayHoldsTheBytesItWasBuiltFrom`, `ASecretArrayBuiltFromNothingHoldsZeros` | An array holds a copy of its bytes, or zeros. |
| `Small_SecretArray.ADestroyedSecretArrayLeavesZeros` | The storage of a destroyed array holds zeros. |

## test_octet_conversion.cpp

| Test | What it proves |
| --- | --- |
| `Small_OctetConversion.AFrameCarriesEachOctetInItsPlace`, `AHashTakesEachByteOfAFrameInItsPlace` | `to_wire()` and `to_octets()` keep every value and its place. |

## test_x25519.cpp

The vectors are those of RFC 7748, sections 5.2 and 6.1.

| Test | What it proves |
| --- | --- |
| `Small_X25519Product.X25519ReturnsThePublishedProduct` | Both products of section 5.2, one of a point whose highest bit is set, equal the published points. |
| `Small_X25519.X25519ReturnsThePublishedKeyAfterOneRound`, `Large_X25519.X25519ReturnsThePublishedKeyAfterAThousandRounds` | The rounds of section 5.2, each of which multiplies the last result, end at the published keys. A round costs 5 to 10 ms in a debug build on a CI runner, so the thousand are large. |
| `Medium_X25519.X25519ReturnsTheKeyOfOpenSSLAfterAHundredRounds` | The key after a hundred of these rounds is the one OpenSSL 3.5 computes. The standard publishes none for that count; OpenSSL gives its keys for 1 and 1000 rounds. |
| `Small_X25519.X25519PublicKeyReturnsThePublishedKey`, `X25519SharedValueReturnsThePublishedValue` | Bob's public key and the value he shares with Alice are those of section 6.1. |
| `Small_X25519SmallOrder.X25519SharedValueRefusesThePoint` | One row per point that gives zero with every key: there is no shared value. |

## test_random_octets.cpp and test_handshake_key.cpp

`draw_random_octets()` reads `std::random_device`, so these tests are medium. Two honest draws of 256
bits collide with probability 2^-256, so a failure means the source is broken.

| Test | What it proves |
| --- | --- |
| `Medium_RandomOctets.DrawRandomOctetsDoesNotRepeat` | Two draws of 32 octets differ. |
| `Medium_RandomOctets.DrawRandomOctetsFillsTheEndOfAnOddLength` | The last octets of a length that is no multiple of the source's word are drawn too. |
| `Medium_HandshakeKey.DrawHandshakeKeyDoesNotRepeat` | Two draws return two different pairs. |
| `Medium_HandshakeKey.DrawHandshakeKeyPairsTheTwoHalves` | The public half is the one of the private half. |

## test_link_keys.cpp

| Test | What it proves |
| --- | --- |
| `Small_LinkKeysTest.DeriveLinkKeysMatchesAnIndependentImplementation` | The two proofs and the two keys of the example, with its secret and with none, are those Python's `hmac` module gives. The test fails when a label, the order of the public keys or the derivation changes, which is a change to the wire protocol. |
| `Small_LinkKeysDifference.DeriveLinkKeysSharesNoValueBetweenTwoConnections` | Another secret, another shared value, another public key of either side or the two public keys swapped changes all four values, so a frame or a proof recorded on one connection is worth nothing on another. |

## test_link_handshake.cpp

The file runs `WorkerHandshake` and `MasterHandshake` against each other in memory.

| Test | What it proves |
| --- | --- |
| `Small_LinkHandshakeRead.TwoSidesWithOneSecretProveItAndShareTheirKeys` | Both sides end as `Proven`, and what one sends with, the other receives with, whatever the size of the reads. |
| `Small_LinkHandshake.TwoSidesWithNoSecretProveThatAndGetNoKeys` | Two empty secrets are `Proven` and carry no keys. |
| `Small_LinkHandshake.AWorkerWithAnotherSecretStopsAtChallenge`, `AWorkerWithASecretRefusesAMasterWithNone` | The worker refuses the master's proof as `WrongProof` and sends none of its own. |
| `Medium_LinkHandshake.TwoConnectionsUnderOneSecretShareNoKey` | Two handshakes with drawn keys end with four different keys. |

## test_master_handshake.cpp

| Test | What it proves |
| --- | --- |
| `Small_MasterHandshakeOpening.OpenRepliesNothingAndDrawsNoKey` | A master sends nothing before it has read a `HELLO`, and a connection that sends none costs it no key. |
| `Small_MasterHandshakeOpening.TakeRefusesAHelloWithoutAKeyOfItsOwn` | A master whose source has no key refuses with `NoKey` and the source's reason. |
| `Small_MasterHandshake.TakeAnswersHelloWithTheMastersKeyAndProof` | A whole `HELLO` is answered with a `CHALLENGE` that holds the master's public key and proof. |
| `Small_MasterHandshake.TakeRefusesAHelloWithAKeyOfSmallOrder` | A public key that agrees with no other is refused without an answer. |
| `Small_MasterHandshake.TakeRefusesItsOwnProofSentBack` | The master's proof does not pass as the worker's, and gets no answer. |
| `Small_MasterHandshake.TakeAnswersAnotherVersionWithReject` | A `HELLO` of another version is answered with `REJECT(version)`, which names the master's version. |
| `Small_MasterHandshakeStranger.TakeRefusesTheHeaderOfAnythingButHello` | One row per opening that is no `HELLO`: it is refused at its 12 bytes, before a payload is read and without an answer. |

## test_worker_handshake.cpp

| Test | What it proves |
| --- | --- |
| `Small_WorkerHandshake.OpenRepliesHelloWithTheWorkersKey` | The worker opens with a `HELLO` that holds its public key and nothing else. |
| `Small_WorkerHandshakeOpening.OpenRefusesWithoutAKeyOfItsOwn` | A worker whose source has no key sends nothing and refuses with `NoKey`. |
| `Small_WorkerHandshake.TakeRefusesAChallengeWithAKeyOfSmallOrder` | A public key that agrees with no other is refused, and no `PROOF` leaves. |
| `Small_WorkerHandshake.TakeRefusesAnotherVersionAndNamesIt` | A master of another version is refused with the version it speaks. |
| `Small_WorkerHandshake.TakeRefusesAWelcomeInPlaceOfAChallenge` | A master that skips its proof is refused at the header. |

## test_frame_sealer.cpp and test_frame_opener.cpp

| Test | What it proves |
| --- | --- |
| `Small_FrameSealer.SealNumbersTheFramesInTheOrderItGetsThem` | Two equal frames are sealed under the numbers 0 and 1. The expected bytes come from a Python model of RFC 8439. |
| `Small_FrameOpener.OpenReturnsThePayloadsInTheOrderTheyWereSealed` | Frames opened in the order they were sealed hold their payloads. |
| `Small_FrameOpener.OpenRefusesAChangedHeader`, `OpenRefusesAChangedPayload` | One changed bit of either does not open. |
| `Small_FrameOpener.OpenRefusesTheFrameBehindADroppedOne`, `OpenRefusesARepeatedFrame` | A frame out of its turn and a frame that comes twice do not open. |
| `Small_FrameOpener.OpenRefusesAFrameOfAnotherKey` | A frame sealed under the key of the other direction does not open. |

## test_frame_encoder.cpp and test_frame_decoder.cpp

| Test | What it proves |
| --- | --- |
| `Small_FrameEncoder.EncodeWithoutKeysLeavesThePayloadAsItIs`, `Small_FrameDecoder.AFrameWithoutKeysComesOutAsItWasSent` | A connection without keys sends the payload as it is, with no tag behind it. |
| `Small_FrameEncoder.EncodeWithKeysAppendsATagTheHeaderDoesNotCount` | The header stays readable and its length leaves the tag out. |
| `Small_FrameDecoder.ASealedFrameComesOutWithItsPayload` | Sealed frames come out with their payloads, an empty one included. |
| `Small_FrameDecoder.TakeHeaderRefusesBytesThatOpenNoFrame` | A header the protocol does not have is a `MalformedFrame` loss. |
| `Small_FrameDecoder.TakeBodyRefusesAChangedPayload`, `TakeBodyRefusesAChangedHeader` | Either change is a `BadSeal` loss, also where the changed header is a valid one. |

## test_unproved_places.cpp

| Test | What it proves |
| --- | --- |
| `Small_UnprovedPlacesTest.PlaceToGiveUpIsTheOldestOfTheAddressWithTheMost` | One row per case: the address with the most connections gives up its oldest one, the newcomer counts for its own address, and between two addresses with as many the older connection goes. |
