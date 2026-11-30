// SPDX-License-Identifier: MIT
#include "util/QMagicEnum.hpp"

#include <iostream>

enum class ChatFlag {
    None = 0,
    One = 1,
    Two = 2,
    Four = 4,
};

template <>
struct magic_enum::customize::enum_range<ChatFlag> {
    static constexpr bool is_flags = true;
};

int main()
{
    using namespace chatterino::qmagicenum;
    // Match the existing upstream QMagicEnum flags contract, including
    // empty serialization for no flags.
    if (magic_enum::enum_count<ChatFlag>() != 3 ||
        magic_enum::enum_index(ChatFlag::None).has_value() ||
        !enumName(ChatFlag::None).isEmpty() ||
        !enumFlagsName(ChatFlag::None).isEmpty() ||
        enumCast<ChatFlag>(u"Four") != ChatFlag::Four ||
        enumFlagsName(static_cast<ChatFlag>(3)) != QStringLiteral("One|Two"))
    {
        std::cerr << "Enum reflection or empty-flag serialization changed\n";
        return 1;
    }
    std::cout << "Enum flags compatibility checks passed\n";
}
