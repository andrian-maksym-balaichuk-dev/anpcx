#pragma once

#include <initializer_list>
#include <limits>

namespace anpcx
{
	/**
	 * @brief A constant set of the enumerators of `E`, for capabilities.
	 */
	template <class E> class EnumSet
	{
	public:
		/**
		 * @brief Makes an empty set.
		 */
		constexpr EnumSet() = default;
		/**
		 * @brief Makes a set of the listed values.
		 *
		 * @param values The members.
		 */
		constexpr EnumSet(const std::initializer_list<E> values)
		{
			for (const auto value : values) { Add(value); }
		}

		/**
		 * @brief Puts a value into the set.
		 *
		 * @param value The value.
		 */
		constexpr void Add(const E value)
		{
			m_bits |= Bit(value);
		}

		/**
		 * @brief Asks whether a value is in the set.
		 *
		 * @param value The value.
		 * @return Whether it is.
		 */
		[[nodiscard]] constexpr bool Has(const E value) const
		{
			return (m_bits & Bit(value)) != 0;
		}

	private:
		static constexpr unsigned Bit(const E value)
		{
			// A value outside the word is never a member.
			const auto index = static_cast<unsigned>(value);
			return (index < std::numeric_limits<unsigned>::digits) ? (1U << index) : 0U;
		}

		unsigned m_bits{ 0 };
	};
}
