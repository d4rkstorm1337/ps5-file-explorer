// PS5 File Explorer - the single screen of the application.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "concepts/concepts.hpp"
namespace hui::app
{
std::span<const ConceptFactory> concept_registry()
{
    static constexpr ConceptFactory kFactories[] = {
        concepts::make_explorer,
    };
    return kFactories;
}
} // namespace hui::app
