// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// @title StableSeed: KEEL's stable seed scheme ("v2") on-chain.
/// @notice Traits keyed by name, never by position: the same bytes32 seed derives the same values here as
///         packages/core/src/stable-seed.ts in JavaScript, bit for bit. Adding a field, adding an option, or reordering
///         a list leaves every other value of an existing token where it was.
///
///         reroll   epoch == 0 ? seed : keccak256(seed ‖ uint32 epoch)
///         fieldId  keccak256(seed ‖ keccak256(stream) ‖ keccak256(path) [‖ uint32 fieldEpoch, when > 0])
///         draw n   keccak256(fieldId ‖ uint32 n)
///         option   keccak256(bytes(key))
///         nodes    keccak256(draw ‖ optionKey ‖ uint32 block): four big-endian 64-bit lanes per block
///
///         pickKey is weighted rendezvous over virtual nodes: an option of weight w owns w uniform 64-bit nodes and the
///         option holding the smallest node wins (ties: the smaller key). P(option i) = w_i / sum(w), exactly; adding an
///         option moves only the tokens that land on it. Cost: ceil(w / 4) hashes per option.
library StableSeed {
    error NoWeight();
    error LengthMismatch();

    /// @notice A rerolled seed. Epoch 0 is the seed itself, so existing tokens never move.
    function reroll(bytes32 seed, uint32 epoch) internal pure returns (bytes32) {
        return epoch == 0 ? seed : keccak256(abi.encodePacked(seed, epoch));
    }

    /// @notice keccak256 of a name (stream, path or option key).
    function id(string memory text) internal pure returns (bytes32) {
        return keccak256(bytes(text));
    }

    /// @notice A field's id from precomputed name ids (cheapest: hoist id(stream) and id(path) to constants).
    function fieldId(bytes32 seed, bytes32 streamId, bytes32 pathId, uint32 fieldEpoch) internal pure returns (bytes32) {
        return fieldEpoch == 0
            ? keccak256(abi.encodePacked(seed, streamId, pathId))
            : keccak256(abi.encodePacked(seed, streamId, pathId, fieldEpoch));
    }

    function fieldId(bytes32 seed, string memory stream, string memory path) internal pure returns (bytes32) {
        return fieldId(seed, id(stream), id(path), 0);
    }

    /// @notice A field's reroll key, as StableSeedRerolls stores field epochs.
    function fieldKey(string memory stream, string memory path) internal pure returns (bytes32) {
        return keccak256(abi.encodePacked(id(stream), id(path)));
    }

    /// @notice The n-th draw of a field (n counts from 0; a field that draws once uses n = 0).
    function drawOf(bytes32 fid, uint32 n) internal pure returns (bytes32 d) {
        assembly ("memory-safe") {
            mstore(0x00, fid)
            mstore(0x20, shl(224, n))
            d := keccak256(0x00, 0x24)
        }
    }

    /// @notice The field's first draw as a uint256.
    function field(bytes32 seed, string memory stream, string memory path) internal pure returns (uint256) {
        return uint256(drawOf(fieldId(seed, stream, path), 0));
    }

    /// @notice An integer in [lo, hi], inclusive: lo + ((u >> 192) * (hi - lo + 1)) >> 64.
    function betweenAt(uint256 u, uint256 lo, uint256 hi) internal pure returns (uint256) {
        return lo + (((u >> 192) * (hi - lo + 1)) >> 64);
    }

    function between(bytes32 seed, string memory stream, string memory path, uint256 lo, uint256 hi) internal pure returns (uint256) {
        return betweenAt(field(seed, stream, path), lo, hi);
    }

    /// @notice True with probability num / den: (u >> 192) * den < num << 64.
    function chanceAt(uint256 u, uint256 num, uint256 den) internal pure returns (bool) {
        return (u >> 192) * den < num << 64;
    }

    function chance(bytes32 seed, string memory stream, string memory path, uint256 num, uint256 den) internal pure returns (bool) {
        return chanceAt(field(seed, stream, path), num, den);
    }

    /// @notice Weighted rendezvous over a draw: the index of the winning key. A weight of 0 never wins.
    function pickKeyAt(bytes32 d, bytes32[] memory keys, uint32[] memory weights) internal pure returns (uint256 best) {
        if (keys.length != weights.length) revert LengthMismatch();
        uint256 bestScore = type(uint256).max;
        bytes32 bestKey;
        bool found;
        for (uint256 i = 0; i < keys.length; ++i) {
            uint256 w = weights[i];
            if (w == 0) continue;
            bytes32 k = keys[i];
            uint256 score = type(uint256).max;
            for (uint256 block_ = 0; block_ * 4 < w; ++block_) {
                uint256 h;
                assembly ("memory-safe") {
                    let m := mload(0x40)
                    mstore(m, d)
                    mstore(add(m, 0x20), k)
                    mstore(add(m, 0x40), shl(224, block_))
                    h := keccak256(m, 0x44)
                }
                uint256 lanes = w - block_ * 4;
                if (lanes > 4) lanes = 4;
                for (uint256 l = 0; l < lanes; ++l) {
                    uint256 v = (h >> (192 - 64 * l)) & 0xffffffffffffffff;
                    if (v < score) score = v;
                }
            }
            if (!found || score < bestScore || (score == bestScore && k < bestKey)) {
                found = true;
                best = i;
                bestScore = score;
                bestKey = k;
            }
        }
        if (!found) revert NoWeight();
    }

    /// @notice The weighted pick of a field's first draw.
    function pickKey(bytes32 seed, string memory stream, string memory path, bytes32[] memory keys, uint32[] memory weights) internal pure returns (uint256) {
        return pickKeyAt(drawOf(fieldId(seed, stream, path), 0), keys, weights);
    }

    /// @notice An unweighted pick (every weight 1).
    function pickKey(bytes32 seed, string memory stream, string memory path, bytes32[] memory keys) internal pure returns (uint256) {
        uint32[] memory weights = new uint32[](keys.length);
        for (uint256 i = 0; i < keys.length; ++i) weights[i] = 1;
        return pickKey(seed, stream, path, keys, weights);
    }
}
