// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {StableSeed} from "./StableSeed.sol";

/// @title StableSeedRerolls: deliberate fresh traits for a token, a range of tokens, or one field of a token.
/// @notice Mix it into a collection and expose the internal actions behind the contract's own access control (a
///         modifier on a wrapper, or _beforeReroll); there is no owner logic here.
///
///         Every action takes the next sequence number. Every reroll takes the next epoch: epochs only grow and are
///         never handed out twice, so a past look cannot come back by accident. _restoreEpoch is the explicit way back
///         to an earlier epoch, and is its own event.
///
///         Resolution for a token: of its own entry and the newest range rule that covers it, the later action wins
///         (so restarting a range restarts every token in it, including ones rerolled before). A field entry applies
///         on top, folded into that field's id, only while it is newer than the token's resolved action. Nothing set:
///         epoch 0, which is the plain seed. packages/core/src/stable-seed.ts (createRerollBook, epochOf,
///         fieldEpochOf) resolves the same data the same way.
abstract contract StableSeedRerolls {
    struct RerollEntry {
        uint32 seq;
        uint32 epoch;
    }

    struct RerollRange {
        uint256 from;
        uint256 to;
        uint32 seq;
        uint32 epoch;
    }

    event Rerolled(uint256 indexed tokenId, uint32 epoch);
    event RangeRerolled(uint256 from, uint256 to, uint32 epoch);
    event FieldRerolled(uint256 indexed tokenId, bytes32 indexed field, uint32 epoch);
    event EpochRestored(uint256 indexed tokenId, uint32 epoch);

    error BadRange();
    error UnknownEpoch();

    uint32 private _rerollSeq;
    uint32 private _lastEpoch;
    mapping(uint256 => RerollEntry) private _tokenRerolls;
    RerollRange[] private _rangeRerolls;
    mapping(uint256 => mapping(bytes32 => RerollEntry)) private _fieldRerolls;

    /// @dev Called before every action (field is 0 for whole-token and range actions). Override to gate or lock.
    function _beforeReroll(uint256 from, uint256 to, bytes32 field) internal virtual {}

    function _reroll(uint256 tokenId) internal returns (uint32 epoch) {
        _beforeReroll(tokenId, tokenId, 0);
        epoch = ++_lastEpoch;
        _tokenRerolls[tokenId] = RerollEntry(++_rerollSeq, epoch);
        emit Rerolled(tokenId, epoch);
    }

    /// @notice Restart every token from..to inclusive ("up to these ones": from = 0).
    function _rerollRange(uint256 from, uint256 to) internal returns (uint32 epoch) {
        if (from > to) revert BadRange();
        _beforeReroll(from, to, 0);
        epoch = ++_lastEpoch;
        _rangeRerolls.push(RerollRange(from, to, ++_rerollSeq, epoch));
        emit RangeRerolled(from, to, epoch);
    }

    /// @notice Reroll one field of a token (field = StableSeed.fieldKey(stream, path)); every other field stays.
    function _rerollField(uint256 tokenId, bytes32 field) internal returns (uint32 epoch) {
        _beforeReroll(tokenId, tokenId, field);
        epoch = ++_lastEpoch;
        _fieldRerolls[tokenId][field] = RerollEntry(++_rerollSeq, epoch);
        emit FieldRerolled(tokenId, field, epoch);
    }

    /// @notice Put a token back on an epoch it (or any token) already had: 0 is the original look. Field rerolls made
    ///         before this action stop applying, so the restored look is exactly that epoch's.
    function _restoreEpoch(uint256 tokenId, uint32 epoch) internal {
        if (epoch > _lastEpoch) revert UnknownEpoch();
        _beforeReroll(tokenId, tokenId, 0);
        _tokenRerolls[tokenId] = RerollEntry(++_rerollSeq, epoch);
        emit EpochRestored(tokenId, epoch);
    }

    function _resolvedReroll(uint256 tokenId) internal view returns (RerollEntry memory best) {
        best = _tokenRerolls[tokenId];
        for (uint256 i = _rangeRerolls.length; i > 0; --i) {
            RerollRange storage r = _rangeRerolls[i - 1];
            if (tokenId >= r.from && tokenId <= r.to) {
                if (r.seq > best.seq) best = RerollEntry(r.seq, r.epoch);
                break;
            }
        }
    }

    /// @notice The epoch a token's seed is rerolled by (0: never).
    function rerollEpochOf(uint256 tokenId) public view returns (uint32) {
        return _resolvedReroll(tokenId).epoch;
    }

    /// @notice A field's epoch for a token (0: none in force).
    function rerollFieldEpochOf(uint256 tokenId, bytes32 field) public view returns (uint32) {
        RerollEntry memory f = _fieldRerolls[tokenId][field];
        return f.seq > _resolvedReroll(tokenId).seq ? f.epoch : 0;
    }

    function lastRerollEpoch() public view returns (uint32) {
        return _lastEpoch;
    }

    function rerollRangeCount() public view returns (uint256) {
        return _rangeRerolls.length;
    }

    /// @notice A token's effective seed.
    function _rerolledSeed(bytes32 seed, uint256 tokenId) internal view returns (bytes32) {
        return StableSeed.reroll(seed, rerollEpochOf(tokenId));
    }

    /// @notice A token's field id with every reroll in force applied.
    function _rerolledFieldId(bytes32 seed, uint256 tokenId, bytes32 streamId, bytes32 pathId) internal view returns (bytes32) {
        RerollEntry memory t = _resolvedReroll(tokenId);
        RerollEntry memory f = _fieldRerolls[tokenId][keccak256(abi.encodePacked(streamId, pathId))];
        return StableSeed.fieldId(StableSeed.reroll(seed, t.epoch), streamId, pathId, f.seq > t.seq ? f.epoch : 0);
    }
}
