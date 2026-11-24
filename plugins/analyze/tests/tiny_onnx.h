// SPDX-License-Identifier: GPL-3.0-or-later
//
// A hand-encoded ONNX model for tests, no network and no Python: one `Mul` of
// the waveform input [1, 2, L] by a constant [S, 2, 1], giving [S, 2, L], i.e.
// stem s = gain[s] * input. Just enough protobuf (varints and
// length-delimited fields) to write the few messages ONNX needs; field
// numbers are those of onnx.proto (ModelProto, GraphProto, NodeProto,
// TensorProto, ValueInfoProto, TypeProto.Tensor, TensorShapeProto).
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace tiny_onnx {

inline void varint(std::string& s, std::uint64_t v) {
    while (v >= 0x80) {
        s.push_back(static_cast<char>((v & 0x7f) | 0x80));
        v >>= 7;
    }
    s.push_back(static_cast<char>(v));
}
inline void field_varint(std::string& s, int field, std::uint64_t v) {
    varint(s, static_cast<std::uint64_t>(field) << 3);
    varint(s, v);
}
inline void field_bytes(std::string& s, int field, const std::string& b) {
    varint(s, (static_cast<std::uint64_t>(field) << 3) | 2);
    varint(s, b.size());
    s += b;
}

// ValueInfoProto: name, float tensor of the given fixed dims.
inline std::string value_info(const std::string& name, const std::vector<std::int64_t>& dims) {
    std::string shape;
    for (const std::int64_t d : dims) {
        std::string dim;
        field_varint(dim, 1, static_cast<std::uint64_t>(d));  // dim_value
        field_bytes(shape, 1, dim);                          // TensorShapeProto.dim
    }
    std::string tensor;
    field_varint(tensor, 1, 1);  // elem_type FLOAT
    field_bytes(tensor, 2, shape);
    std::string type;
    field_bytes(type, 1, tensor);  // TypeProto.tensor_type
    std::string vi;
    field_bytes(vi, 1, name);
    field_bytes(vi, 2, type);
    return vi;
}

// stem[s] = gains[s] * x, x: [1, 2, length].
inline std::string gain_stems_model(const std::vector<float>& gains, std::int64_t length) {
    const std::int64_t S = static_cast<std::int64_t>(gains.size());
    std::string init;  // TensorProto "g" [S, 2, 1]
    field_varint(init, 1, static_cast<std::uint64_t>(S));
    field_varint(init, 1, 2);
    field_varint(init, 1, 1);
    field_varint(init, 2, 1);  // data_type FLOAT
    field_bytes(init, 8, "g");
    std::string raw;
    for (const float g : gains)
        for (int c = 0; c < 2; ++c) raw.append(reinterpret_cast<const char*>(&g), sizeof g);
    field_bytes(init, 9, raw);

    std::string node;  // y = Mul(x, g)
    field_bytes(node, 1, "x");
    field_bytes(node, 1, "g");
    field_bytes(node, 2, "y");
    field_bytes(node, 3, "mul");
    field_bytes(node, 4, "Mul");

    std::string graph;
    field_bytes(graph, 1, node);
    field_bytes(graph, 2, "gain_stems");
    field_bytes(graph, 5, init);
    field_bytes(graph, 11, value_info("x", {1, 2, length}));
    field_bytes(graph, 12, value_info("y", {S, 2, length}));

    std::string opset;
    field_varint(opset, 2, 13);
    std::string model;
    field_varint(model, 1, 8);  // ir_version
    field_bytes(model, 2, "sonora-test");
    field_bytes(model, 7, graph);
    field_bytes(model, 8, opset);
    return model;
}

// y = x * W + b, x: [1, N], W: [N, M] row-major, b: [M], one `Gemm`: a one-layer
// stand-in for a `param_mlp_v1` model (no weights of any trained model).
inline std::string linear_model(const std::vector<float>& w, const std::vector<float>& b, std::int64_t n) {
    const std::int64_t m = static_cast<std::int64_t>(b.size());
    auto tensor = [](const std::string& name, const std::vector<std::int64_t>& dims, const std::vector<float>& v) {
        std::string t;
        for (const std::int64_t d : dims) field_varint(t, 1, static_cast<std::uint64_t>(d));
        field_varint(t, 2, 1);  // data_type FLOAT
        field_bytes(t, 8, name);
        std::string raw;
        for (const float f : v) raw.append(reinterpret_cast<const char*>(&f), sizeof f);
        field_bytes(t, 9, raw);
        return t;
    };
    std::string node;  // y = Gemm(x, W, b)
    field_bytes(node, 1, "x");
    field_bytes(node, 1, "W");
    field_bytes(node, 1, "b");
    field_bytes(node, 2, "y");
    field_bytes(node, 3, "gemm");
    field_bytes(node, 4, "Gemm");

    std::string graph;
    field_bytes(graph, 1, node);
    field_bytes(graph, 2, "linear");
    field_bytes(graph, 5, tensor("W", {n, m}, w));
    field_bytes(graph, 5, tensor("b", {m}, b));
    field_bytes(graph, 11, value_info("x", {1, n}));
    field_bytes(graph, 12, value_info("y", {1, m}));

    std::string opset;
    field_varint(opset, 2, 13);
    std::string model;
    field_varint(model, 1, 8);
    field_bytes(model, 2, "sonora-test");
    field_bytes(model, 7, graph);
    field_bytes(model, 8, opset);
    return model;
}

}  // namespace tiny_onnx
