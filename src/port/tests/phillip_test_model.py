# A tiny ONNX file in slippi-ai's exported layout, written without the onnx package: its int32
# output is the first six int32 inputs (the observation's action, character... come back as the
# controller), so a test can tell which frame's observation an answer came from.
import json, struct, sys

def varint(n):
    out = b''
    while True:
        b = n & 0x7F; n >>= 7
        out += bytes([b | (0x80 if n else 0)])
        if not n: return out
def key(field, wire): return varint(field << 3 | wire)
def ld(field, data): return key(field, 2) + varint(len(data)) + data
def vi(field, n): return key(field, 0) + varint(n)
def s(field, text): return ld(field, text.encode())

def value_info(name, elem, dims):
    shape = b''.join(ld(1, vi(1, d)) for d in dims)
    tensor_type = vi(1, elem) + ld(2, shape)
    return s(1, name) + ld(2, ld(1, tensor_type))
def int64_tensor(name, values):
    return b''.join(vi(1, d) for d in [len(values)]) + vi(2, 7) + s(8, name) + ld(9, struct.pack('<%dq' % len(values), *values))

INT32 = 6
n_in, n_out = 8, 6
inputs_int = ["game.p0.action", "game.p0.character", "game.p1.action", "game.stage", "name", "needs_reset", "game.p0.jumps_left", "game.items.item_0.type"]
inputs_float = ["game.p0.x", "game.p0.y", "game.p1.x", "game.p0.percent", "temperature", "game.randall.x", "game.fod_platforms.left"]
outputs = ["actions.0.main_stick.x", "actions.0.main_stick.y", "actions.0.c_stick.x", "actions.0.c_stick.y", "actions.0.shoulder", "actions.0.buttons.A"]
meta = {
    "format_version": 1, "batch_size": 1,
    "controller": {"type": "default", "default": {"axis_spacing": 16, "shoulder_spacing": 4}},
    "config": {"embed": {"items": {"type": "skip"}, "player": {"with_speeds": False, "with_controller": False}},
               "policy": {"delay": 3, "frame_skip": 1}},
    "agent_config": {"name": "Tester"},
    "name_map": {"Tester": 0, "OTHER#1": 1, "Other": 1, "Third": 2},
    "inputs": {"inputs.int32": [{"name": n, "offset": i, "size": 1} for i, n in enumerate(inputs_int)],
               "inputs.float32": [{"name": n, "offset": i, "size": 1} for i, n in enumerate(inputs_float)]},
    "outputs": {"outputs.int32": [{"name": n, "offset": i, "size": 1} for i, n in enumerate(outputs)]},
    "initial_state": {},
}
node = s(1, "inputs.int32") + s(1, "starts") + s(1, "ends") + s(1, "axes") + s(2, "outputs.int32") + s(3, "slice") + s(4, "Slice")
graph = (ld(1, node) + s(2, "g") + ld(5, int64_tensor("starts", [0])) + ld(5, int64_tensor("ends", [n_out])) +
         ld(5, int64_tensor("axes", [1])) + ld(11, value_info("inputs.int32", INT32, [1, n_in])) +
         ld(12, value_info("outputs.int32", INT32, [1, n_out])))
model = (vi(1, 8) + s(2, "test") + ld(7, graph) + ld(8, s(1, "") + vi(2, 13)) +
         ld(14, s(1, "other_key") + s(2, "x")) + ld(14, s(1, "slippi_ai") + s(2, json.dumps(meta))))
open(sys.argv[1], 'wb').write(model)
