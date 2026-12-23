#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace glim {
// A Marian transformer with 8-bit weights: self-attention in the encoder, simple recurrent
// units in the decoder. The files stay mapped, so the weights need no memory of their own.
class Network {
  public:
    static constexpr int vocabulary = 32000;
    // How eight-bit products are computed. The best one is chosen for the processor.
    enum class Kernel { Plain, Avx2, Vnni };
    struct Output {
        std::vector<int> ids;
        std::vector<int> source; // The source position each output piece looked at most.
    };
    Network(std::string_view model, std::string_view shortlist);
    bool available() const {
        return ready;
    }
    // Thread-safe. The ids have to end with the end-of-sentence piece.
    Output translate(std::span<const int> ids) const;
    // Where each piece of a translation made elsewhere came from.
    std::vector<int> align(std::span<const int> ids, std::span<const int> translated) const;
    static constexpr int width = 384;
    // The vector the model has learned for a piece.
    std::span<const int8_t> vectorOf(int id) const {
        return {embedding.rows[id], size_t(width)};
    }
    static Kernel best();
    void use(Kernel kernel);

  private:
    using Dots = void (*)(const int8_t* a, const int8_t* const* rows, int count, int width,
                          int32_t* out);
    struct Weights {
        std::vector<const int8_t*> rows;
        std::vector<int32_t> sums;
        const float* bias = nullptr;
        int width = 0;
        float scale = 0, unit = 0; // To 8 bits, and from the 32-bit products back.
    };
    struct Norm {
        const float *scale = nullptr, *bias = nullptr;
    };
    struct Attention {
        Weights query, key, value, output;
        Norm norm;
    };
    struct Feed {
        Weights widen, narrow;
        Norm norm;
    };
    struct Layer {
        Weights cell, forget;
        Norm norm;
        Attention attention;
        Feed feed;
    };
    struct Memory {
        std::vector<float> keys, values;
        int length = 0;
    };
    struct Tensor {
        uint64_t type = 0;
        const char* data = nullptr;
        size_t size = 0;
        std::vector<int> shape;
    };
    std::unordered_map<std::string, Tensor> tensors;
    std::vector<Layer> encoder, decoder; // The encoder layers have no recurrent unit.
    std::span<const uint64_t> offsets;
    std::span<const uint32_t> candidates;
    uint64_t frequent = 0;
    Weights embedding;
    float embeddingUnit = 0;
    Dots dots = nullptr;
    bool signedProducts = true;
    bool ready = false;

    // Writes a translation, or only follows the given one.
    Output decode(std::span<const int> ids, std::span<const int> given) const;
    bool readTensors(std::string_view model);
    bool readShortlist(std::string_view file);
    const float* floats(const std::string& name, int size);
    bool weights(Weights& to, const std::string& matrix, const std::string& bias, int out, int in);
    bool attention(Attention& to, const std::string& prefix);
    bool feed(Feed& to, const std::string& prefix);
    std::vector<int> shortlist(std::span<const int> ids) const;
    void embed(int id, int position, float* out) const;
    void multiply(const Weights& weights, const float* in, float* out) const;
    Memory remember(const Attention& attention, const std::vector<float>& states) const;
    int attend(const Attention& attention, const Memory& memory, const float* in, float* out,
               bool locate = false) const;
    void pass(const Feed& feed, const float* in, float* out) const;
};
} // namespace glim
