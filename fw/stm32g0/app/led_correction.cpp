#include "app/led_correction.hpp"


#include <algorithm>
#include <utility>


namespace
{

inline std::uint8_t dotToByte(const MatrixLedCorrection::Matrix::Row & row,
        std::int32_t red, std::int32_t green, std::int32_t blue)
{
    // At most 3 * 32768 * 255 in magnitude, so all products and sums fit in int32_t.
    const std::int32_t sum = row[0] * red + row[1] * green + row[2] * blue;
    const std::int32_t value = sum >> MatrixLedCorrection::FRACTION_BITS;
    // The unsigned check also catches negatives. The inverted sign mask clips to 0 or 255.
    if (static_cast<std::uint32_t>(value) > 255)
        return static_cast<std::uint8_t>(~(value >> 31));
    return static_cast<std::uint8_t>(value);
}

}  // namespace


MatrixLedCorrection::Matrix MatrixLedCorrection::prepareMatrixCoefficients(
        const Matrix & rgb_matrix, WireOrder order, std::uint16_t intensity)
{
    constexpr std::int32_t full_intensity = 256;
    const std::int32_t gain = std::min<std::int32_t>(intensity, full_intensity);
    Matrix matrix;
    for (std::size_t row = 0; row != LED_LENGTH; ++row)
    {
        for (std::size_t col = 0; col != LED_LENGTH; ++col)
            matrix.rows[row][col] = static_cast<std::int16_t>(rgb_matrix.rows[row][col] * gain / full_intensity);
    }

    switch (order)
    {
    case WireOrder::RGB:
        break;
    case WireOrder::GRB:
        std::swap(matrix.rows[0], matrix.rows[1]);
        break;
    case WireOrder::BGR:
        std::swap(matrix.rows[0], matrix.rows[2]);
        break;
    }
    return matrix;
}

std::size_t MatrixLedCorrection::correct(
        const LedState * leds, std::size_t count,
        std::uint8_t * buffer, std::size_t capacity) const
{
    const std::size_t pixels = std::min(count, capacity / LED_LENGTH);
    if (0 == pixels)
        return 0;

    const LedState * const end = leds + pixels;
    for (; leds != end; ++leds, buffer += LED_LENGTH)
    {
        const std::int32_t red = leds->red;
        const std::int32_t green = leds->green;
        const std::int32_t blue = leds->blue;

        buffer[0] = dotToByte(matrix_.rows[0], red, green, blue);
        buffer[1] = dotToByte(matrix_.rows[1], red, green, blue);
        buffer[2] = dotToByte(matrix_.rows[2], red, green, blue);
    }
    return pixels * LED_LENGTH;
}