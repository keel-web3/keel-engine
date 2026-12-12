// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {StableSeed} from "../src/StableSeed.sol";
import {StableSeedRerolls} from "../src/StableSeedRerolls.sol";

// The cheatcodes these tests use (no forge-std: one interface, nothing to install).
interface Vm {
    function readFile(string calldata path) external view returns (string memory);
    function parseJsonBytes32(string calldata json, string calldata key) external pure returns (bytes32);
    function parseJsonString(string calldata json, string calldata key) external pure returns (string memory);
    function parseJsonUint(string calldata json, string calldata key) external pure returns (uint256);
    function parseJsonBool(string calldata json, string calldata key) external pure returns (bool);
    function parseJsonStringArray(string calldata json, string calldata key) external pure returns (string[] memory);
    function parseJsonUintArray(string calldata json, string calldata key) external pure returns (uint256[] memory);
    function toString(uint256 value) external pure returns (string memory);
}

contract RerollHarness is StableSeedRerolls {
    function reroll(uint256 tokenId) external returns (uint32) { return _reroll(tokenId); }
    function rerollRange(uint256 from, uint256 to) external returns (uint32) { return _rerollRange(from, to); }
    function rerollField(uint256 tokenId, bytes32 field) external returns (uint32) { return _rerollField(tokenId, field); }
    function restore(uint256 tokenId, uint32 epoch) external { _restoreEpoch(tokenId, epoch); }
    function rerolledFieldId(bytes32 seed, uint256 tokenId, bytes32 streamId, bytes32 pathId) external view returns (bytes32) {
        return _rerolledFieldId(seed, tokenId, streamId, pathId);
    }
}

// Calls through an external boundary, so the gas figures are what another contract would pay.
contract PickProbe {
    function pick(bytes32 seed, string calldata stream, string calldata path, bytes32[] calldata keys, uint32[] calldata weights) external pure returns (uint256) {
        return StableSeed.pickKey(seed, stream, path, keys, weights);
    }
    function field(bytes32 seed, string calldata stream, string calldata path) external pure returns (uint256) {
        return StableSeed.field(seed, stream, path);
    }
}

contract StableSeedTest {
    Vm private constant vm = Vm(address(uint160(uint256(keccak256("hevm cheat code")))));
    address private constant CONSOLE = 0x000000000000000000636F6e736F6c652e6c6f67;
    string private json;

    function setUp() public {
        json = vm.readFile("../test/fixtures/stable-seed-vectors.json");
    }

    // _log(string, uint256) through a raw staticcall (the console address has no code).
    function _log(string memory label, uint256 value) private view {
        (bool ok, ) = CONSOLE.staticcall(abi.encodeWithSignature("log(string,uint256)", label, value));
        ok;
    }

    function _k(string memory list, uint256 i, string memory leaf) private pure returns (string memory) {
        return string.concat(".", list, "[", vm.toString(i), "].", leaf);
    }

    function _eq(bytes32 a, bytes32 b, string memory what) private pure {
        require(a == b, what);
    }

    function _checkField(uint256 i, bytes32 seed) private view {
        string memory stream = vm.parseJsonString(json, _k("fields", i, "stream"));
        string memory path = vm.parseJsonString(json, _k("fields", i, "path"));
        uint32 fieldEpoch = uint32(vm.parseJsonUint(json, _k("fields", i, "fieldEpoch")));
        bytes32 fid = StableSeed.fieldId(seed, StableSeed.id(stream), StableSeed.id(path), fieldEpoch);
        _eq(fid, vm.parseJsonBytes32(json, _k("fields", i, "fid")), "fieldId");
        if (fieldEpoch == 0) _eq(fid, StableSeed.fieldId(seed, stream, path), "fieldId(strings)");
        uint256 u = uint256(StableSeed.drawOf(fid, uint32(vm.parseJsonUint(json, _k("fields", i, "n")))));
        _checkDraw(i, u);
    }

    function _checkDraw(uint256 i, uint256 u) private view {
        require(bytes32(u) == vm.parseJsonBytes32(json, _k("fields", i, "draw")), "draw");
        uint256 lo = vm.parseJsonUint(json, _k("fields", i, "lo"));
        uint256 hi = vm.parseJsonUint(json, _k("fields", i, "hi"));
        require(StableSeed.betweenAt(u, lo, hi) == vm.parseJsonUint(json, _k("fields", i, "between")), "between");
        uint256 num = vm.parseJsonUint(json, _k("fields", i, "num"));
        uint256 den = vm.parseJsonUint(json, _k("fields", i, "den"));
        require(StableSeed.chanceAt(u, num, den) == vm.parseJsonBool(json, _k("fields", i, "chance")), "chance");
    }

    function test_fieldsMatchJs() public view {
        uint256 n;
        for (uint256 i = 0; ; ++i) {
            try vm.parseJsonBytes32(json, _k("fields", i, "seed")) returns (bytes32 seed) {
                _checkField(i, seed);
                ++n;
            } catch {
                break;
            }
        }
        require(n == 200, "expected 200 field vectors");
    }

    function test_picksMatchJs() public view {
        uint256 n;
        for (uint256 i = 0; ; ++i) {
            try vm.parseJsonBytes32(json, _k("picks", i, "seed")) returns (bytes32 seed) {
                string[] memory names = vm.parseJsonStringArray(json, _k("picks", i, "keys"));
                uint256[] memory w = vm.parseJsonUintArray(json, _k("picks", i, "weights"));
                bytes32[] memory keys = new bytes32[](names.length);
                uint32[] memory weights = new uint32[](names.length);
                for (uint256 j = 0; j < names.length; ++j) {
                    keys[j] = StableSeed.id(names[j]);
                    weights[j] = uint32(w[j]);
                }
                uint256 got = StableSeed.pickKey(seed, vm.parseJsonString(json, _k("picks", i, "stream")), vm.parseJsonString(json, _k("picks", i, "path")), keys, weights);
                require(got == vm.parseJsonUint(json, _k("picks", i, "index")), "pick index");
                ++n;
            } catch {
                break;
            }
        }
        require(n == 320, "expected 320 pick vectors");
    }

    function test_rerollsMatchJs() public {
        RerollHarness h = new RerollHarness();
        for (uint256 i = 0; ; ++i) {
            try vm.parseJsonUint(json, _k("rerolls.ops", i, "kind")) returns (uint256 kind) {
                uint256 a = vm.parseJsonUint(json, _k("rerolls.ops", i, "a"));
                if (kind == 0) h.reroll(a);
                else if (kind == 1) h.rerollRange(a, vm.parseJsonUint(json, _k("rerolls.ops", i, "b")));
                else if (kind == 2) h.rerollField(a, StableSeed.fieldKey(vm.parseJsonString(json, _k("rerolls.ops", i, "stream")), vm.parseJsonString(json, _k("rerolls.ops", i, "path"))));
                else h.restore(a, uint32(vm.parseJsonUint(json, _k("rerolls.ops", i, "epoch"))));
            } catch {
                break;
            }
        }
        uint256 n;
        for (uint256 i = 0; ; ++i) {
            try vm.parseJsonUint(json, _k("rerolls.queries", i, "tokenId")) returns (uint256 tokenId) {
                bytes32 seed = vm.parseJsonBytes32(json, _k("rerolls.queries", i, "seed"));
                string memory stream = vm.parseJsonString(json, _k("rerolls.queries", i, "stream"));
                string memory path = vm.parseJsonString(json, _k("rerolls.queries", i, "path"));
                uint32 epoch = h.rerollEpochOf(tokenId);
                require(epoch == vm.parseJsonUint(json, _k("rerolls.queries", i, "epoch")), "epoch");
                require(h.rerollFieldEpochOf(tokenId, StableSeed.fieldKey(stream, path)) == vm.parseJsonUint(json, _k("rerolls.queries", i, "fieldEpoch")), "field epoch");
                _eq(StableSeed.reroll(seed, epoch), vm.parseJsonBytes32(json, _k("rerolls.queries", i, "rerolled")), "rerolled seed");
                _eq(h.rerolledFieldId(seed, tokenId, StableSeed.id(stream), StableSeed.id(path)), vm.parseJsonBytes32(json, _k("rerolls.queries", i, "fid")), "rerolled field id");
                ++n;
            } catch {
                break;
            }
        }
        require(n == 48, "expected 48 reroll queries");
    }

    function test_rerollRules() public {
        RerollHarness h = new RerollHarness();
        require(h.rerollEpochOf(7) == 0, "untouched is epoch 0");
        require(h.reroll(7) == 1 && h.rerollRange(0, 9) == 2 && h.rerollEpochOf(7) == 2, "a later range restarts a rerolled token");
        require(h.rerollEpochOf(10) == 0, "outside the range");
        h.restore(7, 1);
        require(h.rerollEpochOf(7) == 1, "restore is the newest action");
        require(h.rerollField(7, StableSeed.fieldKey("s", "hair")) == 3, "epochs only grow");
        try h.restore(7, 99) { revert("restored an unused epoch"); } catch {}
        try h.rerollRange(5, 4) { revert("accepted from > to"); } catch {}
    }

    // ------------------------------------------------------------ gas (forge test -vv prints it)

    function _list(uint256 options, uint32 weight) private pure returns (bytes32[] memory keys, uint32[] memory weights) {
        keys = new bytes32[](options);
        weights = new uint32[](options);
        for (uint256 i = 0; i < options; ++i) {
            keys[i] = keccak256(abi.encodePacked("option-", i));
            weights[i] = weight;
        }
    }

    function _gasPick(PickProbe p, string memory label, bytes32[] memory keys, uint32[] memory weights) private view {
        uint256 g = gasleft();
        p.pick(bytes32(uint256(42)), "my-game.hero", "hair", keys, weights);
        _log(label, g - gasleft());
    }

    function test_gas() public {
        PickProbe p = new PickProbe();
        uint256 g = gasleft();
        p.field(bytes32(uint256(42)), "my-game.hero", "hair");
        _log("gas field (one draw, string names)", g - gasleft());
        (bytes32[] memory k, uint32[] memory w) = _list(3, 1);
        _gasPick(p, "gas pick 3 options x weight 1", k, w);
        (k, w) = _list(8, 1);
        _gasPick(p, "gas pick 8 options x weight 1", k, w);
        (k, w) = _list(6, 4);
        _gasPick(p, "gas pick 6 options x weight 4 (total 24)", k, w);
        (k, w) = _list(10, 10);
        _gasPick(p, "gas pick 10 options x weight 10 (total 100)", k, w);
        (k, w) = _list(9, 222);
        _gasPick(p, "gas pick 9 options x weight 222 (total 1998)", k, w);

        for (uint256 rules = 0; rules <= 100; rules = rules == 0 ? 1 : rules * 10) {
            RerollHarness h = new RerollHarness();
            for (uint256 i = 0; i < rules; ++i) h.rerollRange(1000 + i * 10, 1000 + i * 10 + 5);
            h.reroll(3);
            g = gasleft();
            h.rerollEpochOf(4); // no rule matches: the worst case walks every rule
            _log(string.concat("gas resolver, no match, range rules = ", vm.toString(rules)), g - gasleft());
            g = gasleft();
            h.rerolledFieldId(bytes32(uint256(42)), 4, StableSeed.id("my-game.hero"), StableSeed.id("hair"));
            _log(string.concat("gas rerolled field id, range rules = ", vm.toString(rules)), g - gasleft());
        }
    }
}
