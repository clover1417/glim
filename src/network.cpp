#include "network.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <numeric>
#ifdef __x86_64__
#include <cpuid.h>
#include <immintrin.h>
#endif
#if defined(__x86_64__) && defined(__ELF__) && !defined(__clang__)
#define GLIM_VECTORS __attribute__((target_clones("arch=x86-64-v3", "default")))
#else
#define GLIM_VECTORS
#endif

namespace glim {
namespace {
constexpr int dim = Network::width, wide = 1536, heads = 8, depth = dim / heads;
constexpr int encoderDepth = 6, decoderDepth = 4;
constexpr int finish = 0; // The end-of-sentence piece.
constexpr uint64_t eightBits = 0x4101, floating = 0x404, listMagic = 0xF11A48D5013417F5;

void plainDots(const int8_t* a, const int8_t* const* rows, int count, int width, int32_t* out) {
    for (int r = 0; r < count; ++r) {
        int32_t sum = 0;
        for (int i = 0; i < width; ++i)
            sum += int32_t(a[i]) * rows[r][i];
        out[r] = sum;
    }
}
#ifdef __x86_64__
// Adds the eight lanes of each of eight registers.
[[gnu::target("avx2"), gnu::always_inline]] inline __m256i total(const __m256i* s) {
    const auto low = _mm256_hadd_epi32(_mm256_hadd_epi32(s[0], s[1]), _mm256_hadd_epi32(s[2], s[3]));
    const auto high = _mm256_hadd_epi32(_mm256_hadd_epi32(s[4], s[5]), _mm256_hadd_epi32(s[6], s[7]));
    return _mm256_add_epi32(_mm256_permute2x128_si256(low, high, 0x20),
                            _mm256_permute2x128_si256(low, high, 0x31));
}
// The weights and values stay within 127, so two products always fit in 16 bits.
[[gnu::target("avx2")]] void avx2Dots(const int8_t* a, const int8_t* const* rows, int count, int width,
                                      int32_t* out) {
    const auto ones = _mm256_set1_epi16(1);
    for (int r = 0; r < count; r += 8) {
        const int lanes = std::min(8, count - r);
        __m256i sums[8] = {};
        for (int i = 0; i < width; i += 32) {
            const auto x = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + i));
            const auto size = _mm256_abs_epi8(x);
            for (int k = 0; k < lanes; ++k) {
                const auto w = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rows[r + k] + i));
                const auto pairs = _mm256_maddubs_epi16(size, _mm256_sign_epi8(w, x));
                sums[k] = _mm256_add_epi32(sums[k], _mm256_madd_epi16(pairs, ones));
            }
        }
        alignas(32) int32_t line[8];
        _mm256_store_si256(reinterpret_cast<__m256i*>(line), total(sums));
        std::copy_n(line, lanes, out + r);
    }
}
#if defined(bit_AVXVNNI) && __has_include(<avxvnniintrin.h>)
#define GLIM_VNNI
// Here the values are unsigned. The caller takes the added 128 away again.
[[gnu::target("avx2,avxvnni")]] void vnniDots(const int8_t* a, const int8_t* const* rows, int count,
                                              int width, int32_t* out) {
    const auto shift = _mm256_set1_epi8(char(0x80));
    int r = 0;
    for (; r + 8 <= count; r += 8) {
        const auto* w = rows + r;
        __m256i s[8] = {};
        for (int i = 0; i < width; i += 32) {
            const auto x =
                _mm256_xor_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + i)), shift);
            auto add = [&](int k) __attribute__((target("avx2,avxvnni"), always_inline)) {
                s[k] = _mm256_dpbusd_avx_epi32(
                    s[k], x, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(w[k] + i)));
            };
            add(0), add(1), add(2), add(3), add(4), add(5), add(6), add(7);
        }
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(out + r), total(s));
    }
    for (; r < count; ++r) {
        __m256i s[8] = {};
        for (int i = 0; i < width; i += 32)
            s[0] = _mm256_dpbusd_avx_epi32(
                s[0],
                _mm256_xor_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + i)), shift),
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rows[r] + i)));
        out[r] = _mm256_extract_epi32(total(s), 0);
    }
}
#endif
#endif

GLIM_VECTORS void quantize(const float* in, float scale, int8_t* out, int width) {
    for (int i = 0; i < width; ++i)
        out[i] = int8_t(int(std::nearbyint(std::clamp(in[i] * scale, -127.f, 127.f))));
}
// The products back to real numbers. `added` is what the kernel added to each input value.
GLIM_VECTORS void restore(const int32_t* in, const int32_t* sums, int added, float unit,
                          const float* bias, float* out, int count) {
    if (!bias)
        for (int i = 0; i < count; ++i)
            out[i] = float(in[i] - added * sums[i]) * unit;
    else
        for (int i = 0; i < count; ++i)
            out[i] = float(in[i] - added * sums[i]) * unit + bias[i];
}
// The Cephes polynomial, which compilers can turn into vector instructions.
[[gnu::always_inline]] inline float power(float x) {
    x = std::clamp(x, -87.f, 88.f);
    const float n = std::nearbyint(x * 1.44269504088896341f);
    const float r = x - n * 0.693359375f + n * 2.12194440e-4f;
    float y = 1.9875691500e-4f;
    for (const float c :
         {1.3981999507e-3f, 8.3334519073e-3f, 4.1665795894e-2f, 1.6666665459e-1f, 5.0000001201e-1f})
        y = y * r + c;
    y = y * r * r + r + 1.f;
    return y * std::bit_cast<float>((int(n) + 127) << 23);
}
GLIM_VECTORS void normalize(const float* in, const float* residual, const float* scale,
                            const float* bias, float* out) {
    float mean = 0, spread = 0;
    for (int i = 0; i < dim; ++i)
        mean += in[i] + residual[i];
    mean /= dim;
    for (int i = 0; i < dim; ++i) {
        const float distance = in[i] + residual[i] - mean;
        spread += distance * distance;
    }
    const float factor = 1.f / std::sqrt(spread / dim + 1e-6f);
    for (int i = 0; i < dim; ++i)
        out[i] = (in[i] + residual[i] - mean) * factor * scale[i] + bias[i];
}
// One head: how much `query` looks at each of the `length` keys, and the mix of their values.
GLIM_VECTORS void look(const float* query, const float* keys, const float* values, int length,
                       float* scores, float* out) {
    static const float scale = 1.f / std::sqrt(float(depth));
    for (int j = 0; j < length; ++j) {
        float sum = 0;
        for (int i = 0; i < depth; ++i)
            sum += query[i] * keys[j * dim + i];
        scores[j] = sum * scale;
    }
    float highest = scores[0], sum = 0;
    for (int j = 1; j < length; ++j)
        highest = std::max(highest, scores[j]);
    for (int j = 0; j < length; ++j)
        scores[j] = power(scores[j] - highest);
    for (int j = 0; j < length; ++j)
        sum += scores[j];
    std::fill_n(out, depth, 0.f);
    for (int j = 0; j < length; ++j) {
        const float part = scores[j] / sum;
        for (int i = 0; i < depth; ++i)
            out[i] += part * values[j * dim + i];
    }
}
GLIM_VECTORS void rectify(float* x, int count) {
    for (int i = 0; i < count; ++i)
        x[i] = std::max(x[i], 0.f);
}
GLIM_VECTORS void recur(const float* fresh, const float* gate, float* cell, float* out) {
    for (int i = 0; i < dim; ++i) {
        const float keep = 1.f / (1.f + power(-gate[i]));
        cell[i] = keep * cell[i] + (1.f - keep) * fresh[i];
        out[i] = std::max(cell[i], 0.f);
    }
}
} // namespace

Network::Kernel Network::best() {
#ifdef __x86_64__
    if (__builtin_cpu_supports("avx2")) {
#ifdef GLIM_VNNI
        unsigned int a, b, c, d;
        if (__get_cpuid_count(7, 1, &a, &b, &c, &d) && (a & bit_AVXVNNI))
            return Kernel::Vnni;
#endif
        return Kernel::Avx2;
    }
#endif
    return Kernel::Plain;
}
void Network::use([[maybe_unused]] Kernel kernel) {
    dots = plainDots;
    signedProducts = true;
#ifdef __x86_64__
    if (kernel == Kernel::Avx2)
        dots = avx2Dots;
#endif
#ifdef GLIM_VNNI
    if (kernel == Kernel::Vnni) {
        dots = vnniDots;
        signedProducts = false;
    }
#endif
}

Network::Network(std::string_view model, std::string_view shortlistFile) {
    use(best());
    if (!readTensors(model) || !readShortlist(shortlistFile))
        return;
    const auto& table = tensors["Wemb"];
    if (table.type != eightBits || table.shape != std::vector{vocabulary, dim} ||
        table.size < size_t(vocabulary) * dim + sizeof(float))
        return;
    // The output layer reuses the embedding, which the file does not transpose.
    const float* outputScale = floats("none_QuantMultA", 1);
    embedding.bias = floats("decoder_ff_logit_out_b", vocabulary);
    if (!outputScale || !embedding.bias)
        return;
    float quantized;
    std::memcpy(&quantized, table.data + vocabulary * dim, sizeof quantized);
    if (!(quantized > 0 && *outputScale > 0 && std::isfinite(quantized * *outputScale)))
        return;
    embedding.width = dim;
    embedding.scale = *outputScale;
    embedding.unit = 1.f / (quantized * *outputScale);
    embeddingUnit = std::sqrt(float(dim)) / quantized;
    for (int i = 0; i < vocabulary; ++i)
        embedding.rows.push_back(reinterpret_cast<const int8_t*>(table.data) + i * dim);

    encoder.resize(encoderDepth);
    decoder.resize(decoderDepth);
    bool complete = true;
    for (int i = 0; i < encoderDepth; ++i) {
        const auto prefix = "encoder_l" + std::to_string(i + 1);
        complete = complete && attention(encoder[i].attention, prefix + "_self") &&
                   feed(encoder[i].feed, prefix + "_ffn");
    }
    for (int i = 0; i < decoderDepth; ++i) {
        const auto prefix = "decoder_l" + std::to_string(i + 1);
        auto& layer = decoder[i];
        layer.norm = {floats(prefix + "_rnn_ffn_ln_scale", dim),
                      floats(prefix + "_rnn_ffn_ln_bias", dim)};
        complete = complete && layer.norm.scale && layer.norm.bias &&
                   weights(layer.cell, prefix + "_rnn_W", {}, dim, dim) &&
                   weights(layer.forget, prefix + "_rnn_Wf", prefix + "_rnn_bf", dim, dim) &&
                   attention(layer.attention, prefix + "_context") && feed(layer.feed, prefix + "_ffn");
    }
    for (auto& row : embedding.rows)
        embedding.sums.push_back(std::accumulate(row, row + dim, 0));
    ready = complete;
}
bool Network::readTensors(std::string_view file) {
    size_t at = 0;
    auto read = [&](auto& value) {
        if (file.size() - at < sizeof value)
            return false;
        std::memcpy(&value, file.data() + at, sizeof value);
        at += sizeof value;
        return true;
    };
    uint64_t version = 0, count = 0;
    if (!read(version) || version != 1 || !read(count) || count > 10000)
        return false;
    struct Header {
        uint64_t name, type, rank, size;
    };
    std::vector<Header> headers(count);
    for (auto& header : headers)
        if (!read(header))
            return false;
    std::vector<std::pair<std::string, Tensor>> found;
    for (const auto& header : headers) {
        if (!header.name || header.name > file.size() - at)
            return false;
        found.push_back({std::string(file.substr(at, header.name - 1)), {}});
        at += header.name;
    }
    for (size_t i = 0; i < count; ++i) {
        found[i].second.type = headers[i].type;
        if (headers[i].rank > 8)
            return false;
        for (uint64_t k = 0; k < headers[i].rank; ++k) {
            int32_t size;
            if (!read(size))
                return false;
            found[i].second.shape.push_back(size);
        }
    }
    uint64_t padding = 0;
    if (!read(padding) || padding > file.size() - at)
        return false;
    at += padding;
    for (size_t i = 0; i < count; ++i) {
        if (headers[i].size > file.size() - at)
            return false;
        found[i].second.data = file.data() + at;
        found[i].second.size = headers[i].size;
        at += headers[i].size;
        tensors.insert(std::move(found[i]));
    }
    return true;
}
bool Network::readShortlist(std::string_view file) {
    std::array<uint64_t, 6> header; // Magic, checksum, frequent words, candidates, two sizes.
    if (file.size() < sizeof header)
        return false;
    std::memcpy(header.data(), file.data(), sizeof header);
    const auto rows = header[4], count = header[5];
    if (header[0] != listMagic || rows != vocabulary + 1 || count > file.size() ||
        file.size() != sizeof header + rows * sizeof(uint64_t) + count * sizeof(uint32_t))
        return false;
    frequent = std::min<uint64_t>(header[2], vocabulary);
    offsets = {reinterpret_cast<const uint64_t*>(file.data() + sizeof header), rows};
    candidates = {reinterpret_cast<const uint32_t*>(offsets.data() + rows), count};
    return std::ranges::is_sorted(offsets) && offsets.back() == count &&
           std::ranges::all_of(candidates, [](uint32_t id) { return id < vocabulary; });
}
const float* Network::floats(const std::string& name, int size) {
    const auto& tensor = tensors[name];
    const bool fits = tensor.type == floating && tensor.size >= size * sizeof(float) &&
                      reinterpret_cast<uintptr_t>(tensor.data) % alignof(float) == 0;
    return fits ? reinterpret_cast<const float*>(tensor.data) : nullptr;
}
bool Network::weights(Weights& to, const std::string& matrix, const std::string& bias, int out,
                      int in) {
    const auto& tensor = tensors[matrix];
    const float* scale = floats(matrix + "_QuantMultA", 1);
    // The file keeps these transposed: the weights of one output lie side by side.
    if (tensor.type != eightBits || tensor.shape != std::vector{in, out} || !scale ||
        tensor.size < size_t(in) * out + sizeof(float))
        return false;
    float quantized;
    std::memcpy(&quantized, tensor.data + size_t(in) * out, sizeof quantized);
    if (!(quantized > 0 && *scale > 0 && std::isfinite(quantized * *scale)))
        return false;
    to.width = in;
    to.scale = *scale;
    to.unit = 1.f / (quantized * *scale);
    to.bias = bias.empty() ? nullptr : floats(bias, out);
    for (int i = 0; i < out; ++i) {
        const auto* row = reinterpret_cast<const int8_t*>(tensor.data) + size_t(i) * in;
        to.rows.push_back(row);
        to.sums.push_back(std::accumulate(row, row + in, 0));
    }
    return bias.empty() || to.bias;
}
bool Network::attention(Attention& to, const std::string& prefix) {
    to.norm = {floats(prefix + "_Wo_ln_scale", dim), floats(prefix + "_Wo_ln_bias", dim)};
    return to.norm.scale && to.norm.bias &&
           weights(to.query, prefix + "_Wq", prefix + "_bq", dim, dim) &&
           weights(to.key, prefix + "_Wk", prefix + "_bk", dim, dim) &&
           weights(to.value, prefix + "_Wv", prefix + "_bv", dim, dim) &&
           weights(to.output, prefix + "_Wo", prefix + "_bo", dim, dim);
}
bool Network::feed(Feed& to, const std::string& prefix) {
    to.norm = {floats(prefix + "_ffn_ln_scale", dim), floats(prefix + "_ffn_ln_bias", dim)};
    return to.norm.scale && to.norm.bias &&
           weights(to.widen, prefix + "_W1", prefix + "_b1", wide, dim) &&
           weights(to.narrow, prefix + "_W2", prefix + "_b2", dim, wide);
}

std::vector<int> Network::shortlist(std::span<const int> ids) const {
    std::vector<char> chosen(vocabulary, 0);
    std::fill_n(chosen.begin(), frequent, 1);
    for (const int id : ids) {
        chosen[id] = 1; // Names and numbers are often copied.
        for (auto k = offsets[id]; k < offsets[id + 1]; ++k)
            chosen[candidates[k]] = 1;
    }
    std::vector<int> result;
    for (int i = 0; i < vocabulary; ++i)
        if (chosen[i])
            result.push_back(i);
    return result;
}
void Network::embed(int id, int position, float* out) const {
    static const auto waves = [] {
        std::array<float, dim / 2> speed;
        for (int i = 0; i < dim / 2; ++i)
            speed[i] = std::pow(1e-4f, float(i) / (dim / 2 - 1));
        return speed;
    }();
    for (int i = 0; i < dim / 2; ++i) {
        out[i] = std::sin(position * waves[i]);
        out[i + dim / 2] = std::cos(position * waves[i]);
    }
    if (id >= 0)
        for (int i = 0; i < dim; ++i)
            out[i] += embedding.rows[id][i] * embeddingUnit;
}
void Network::multiply(const Weights& w, const float* in, float* out) const {
    alignas(32) std::array<int8_t, wide> small;
    thread_local std::vector<int32_t> products;
    const int count = int(w.rows.size());
    products.resize(count);
    quantize(in, w.scale, small.data(), w.width);
    dots(small.data(), w.rows.data(), count, w.width, products.data());
    restore(products.data(), w.sums.data(), signedProducts ? 0 : 128, w.unit, w.bias, out, count);
}
Network::Memory Network::remember(const Attention& a, const std::vector<float>& states) const {
    Memory memory{std::vector<float>(states.size()), std::vector<float>(states.size()),
                  int(states.size()) / dim};
    for (int i = 0; i < memory.length; ++i) {
        multiply(a.key, states.data() + i * dim, memory.keys.data() + i * dim);
        multiply(a.value, states.data() + i * dim, memory.values.data() + i * dim);
    }
    return memory;
}
int Network::attend(const Attention& a, const Memory& memory, const float* in, float* out,
                    bool locate) const {
    alignas(32) std::array<float, dim> query, mixed, result;
    thread_local std::vector<float> scores;
    scores.resize(memory.length);
    multiply(a.query, in, query.data());
    int strongest = -1;
    for (int head = 0; head < heads; ++head) {
        const int at = head * depth;
        look(query.data() + at, memory.keys.data() + at, memory.values.data() + at, memory.length,
             scores.data(), mixed.data() + at);
        // Training taught the first head where each word comes from.
        if (locate && head == 0)
            strongest = int(std::ranges::max_element(scores) - scores.begin());
    }
    multiply(a.output, mixed.data(), result.data());
    normalize(result.data(), in, a.norm.scale, a.norm.bias, out);
    return strongest;
}
void Network::pass(const Feed& f, const float* in, float* out) const {
    alignas(32) std::array<float, wide> middle;
    alignas(32) std::array<float, dim> result;
    multiply(f.widen, in, middle.data());
    rectify(middle.data(), wide);
    multiply(f.narrow, middle.data(), result.data());
    normalize(result.data(), in, f.norm.scale, f.norm.bias, out);
}

Network::Output Network::translate(std::span<const int> ids) const {
    return decode(ids, {});
}
std::vector<int> Network::align(std::span<const int> ids, std::span<const int> translated) const {
    return translated.empty() ? std::vector<int>{} : decode(ids, translated).source;
}
Network::Output Network::decode(std::span<const int> ids, std::span<const int> given) const {
    const int length = int(ids.size());
    std::vector<float> states(size_t(length) * dim), next(states.size());
    for (int i = 0; i < length; ++i)
        embed(ids[i], i, states.data() + i * dim);
    for (const auto& layer : encoder) {
        const auto memory = remember(layer.attention, states);
        for (int i = 0; i < length; ++i) {
            attend(layer.attention, memory, states.data() + i * dim, next.data() + i * dim);
            pass(layer.feed, next.data() + i * dim, states.data() + i * dim);
        }
    }
    std::vector<Memory> memories;
    for (const auto& layer : decoder)
        memories.push_back(remember(layer.attention, states));

    const auto words = given.empty() ? shortlist(ids) : std::vector<int>{};
    Weights choice;
    choice.width = dim;
    choice.scale = embedding.scale;
    choice.unit = embedding.unit;
    std::vector<float> bias, scores(words.size());
    for (const int id : words) {
        choice.rows.push_back(embedding.rows[id]);
        choice.sums.push_back(embedding.sums[id]);
        bias.push_back(embedding.bias[id]);
    }
    choice.bias = bias.data();

    Output result;
    std::array<std::array<float, dim>, decoderDepth> cells{};
    alignas(32) std::array<float, dim> state, fresh, gate, turned, placed;
    int last = -1;
    const int most = given.empty() ? 3 * length + 8 : int(given.size());
    for (int step = 0; step < most; ++step) {
        embed(last, step, state.data());
        int source = -1;
        for (int i = 0; i < decoderDepth; ++i) {
            const auto& layer = decoder[i];
            multiply(layer.cell, state.data(), fresh.data());
            multiply(layer.forget, state.data(), gate.data());
            recur(fresh.data(), gate.data(), cells[i].data(), turned.data());
            normalize(turned.data(), state.data(), layer.norm.scale, layer.norm.bias, placed.data());
            source = attend(layer.attention, memories[i], placed.data(), turned.data(),
                            i + 1 == decoderDepth);
            pass(layer.feed, turned.data(), state.data());
        }
        if (given.empty()) {
            multiply(choice, state.data(), scores.data());
            last = words[std::ranges::max_element(scores) - scores.begin()];
            if (last == finish)
                break;
        } else
            last = given[step];
        result.ids.push_back(last);
        result.source.push_back(source);
    }
    return result;
}
} // namespace glim
