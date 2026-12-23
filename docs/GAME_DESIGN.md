# Fractured Frontier — living game design

**Status:** Phase 0 draft. Working title and names are provisional.

## Vision
An original dark-fantasy survival RPG set in a frontier transformed by a long-ago cataclysm. The player chooses their own purpose rather than being a predetermined hero.

Design pillars:
- Classless, varied builds and skill-based combat.
- Exploration, gathering, crafting, and meaningful environmental adaptation.
- Optional settlements, specialized workers, and eventual supply networks.
- Survival choices that reward preparation without unnecessary repetition.
- Original lore, creatures, world, and assets.

## Initial playable prototype
A small wilderness environment; one third-person character; movement and interaction; one melee weapon and hostile creature; gatherable resources; basic inventory; craftable campfire and shelter; basic save/load. Placeholder assets are acceptable. No multiplayer, extensive world simulation, or advanced crafting economy yet.

## Provisional realms
Verdant Wilds (predators and exposure), Cinderwastes (heat and toxic ash), Frostbound Expanse (cold and blizzards), Hollow Mire (toxins and hazardous terrain), and The Fracture (magical corruption and distorted physics). Each should offer different resources and useful equipment.

## Roadmap
- Phase 0: design, environment, Git, security.
- Phase 1: movement, camera, interaction.
- Phase 2: combat, attributes, basic enemy AI.
- Phase 3: inventory, equipment, survival, crafting.
- Phase 4: realm-specific adaptation.
- Phase 5: building and settlements.
- Phase 6: NPC professions and supply chains.
- Phase 7: factions, raids, diplomacy.
- Phase 8: cooperative PvE multiplayer, deferred.
- Phase 9: optional competitive PvP, deferred.

## Technical direction
Unreal Engine 5, C++ for core gameplay systems and Blueprints where appropriate. Use modular, data-driven design as complexity justifies it, with testable milestones. Avoid overengineering multiplayer or logistics before the core loop works.

Primary source editor: VS Code. Unreal Editor remains the asset editing and playtesting environment. Use compatible MSVC Build Tools and Windows SDK on Windows.

## Open decisions
Engine version, actual project identifier, project path, exact first map, combat mechanics, survival variables, and initial acceptance tests remain to be agreed.
