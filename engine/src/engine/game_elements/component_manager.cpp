#include "component_manager.h"

#include <engine/class_registry/class_registry.h>

#if defined(BONES_ZIG_GAMEPLAY)
namespace
{
	struct ZigComponentRegistry
	{
		std::unordered_map<uint32_t, std::weak_ptr<Component>> byHandle;
		std::unordered_map<Component*, uint32_t> byPointer;
	};

	ZigComponentRegistry& ZigRegistry()
	{
		// Intentionally leaked: the registry can be touched during static
		// destruction of the component lists.
		static ZigComponentRegistry* registry = new ZigComponentRegistry();
		return *registry;
	}
}

namespace ComponentZig
{
	uint32_t RegisterComponent(const std::shared_ptr<Component>& component, size_t typeId)
	{
		if (!component)
			return 0;

		ZigComponentRegistry& registry = ZigRegistry();
		const auto existing = registry.byPointer.find(component.get());
		if (existing != registry.byPointer.end())
		{
			bz_gp_component_destroy(existing->second);
			registry.byHandle.erase(existing->second);
			registry.byPointer.erase(existing);
		}

		const uint32_t handle = bz_gp_component_create(0, static_cast<uint64_t>(typeId));
		if (handle == 0)
			return 0;

		registry.byHandle[handle] = component;
		registry.byPointer[component.get()] = handle;
		bz_gp_component_set_enabled(handle, component->IsEnabled());
		return handle;
	}

	void UnregisterComponent(const std::shared_ptr<Component>& component)
	{
		if (!component)
			return;

		ZigComponentRegistry& registry = ZigRegistry();
		const auto it = registry.byPointer.find(component.get());
		if (it == registry.byPointer.end())
			return;

		bz_gp_component_destroy(it->second);
		registry.byHandle.erase(it->second);
		registry.byPointer.erase(it);
	}

	std::shared_ptr<Component> ResolveComponent(uint32_t handle)
	{
		if (handle == 0)
			return nullptr;

		ZigComponentRegistry& registry = ZigRegistry();
		const auto it = registry.byHandle.find(handle);
		if (it == registry.byHandle.end())
			return nullptr;

		const std::shared_ptr<Component> component = it->second.lock();
		if (!component)
			registry.byHandle.erase(it);
		return component;
	}
}
#endif

bool ComponentManager::GetCompnentDisabledLoop(size_t typeId)
{
	const ClassRegistry::ClassInfo* classInfo = ClassRegistry::GetClassInfoById(typeId);
	if (classInfo != nullptr)
	{
		return classInfo->disableUpdateLoop;
	}

	XASSERT(false, "[ComponentManager::GetCompnentDisabledLoop] ClassInfo not found");
	return false;
}

bool BaseComponentList::IsComponentLocalActive(const std::shared_ptr<Component>& component)
{
	return component->GetGameObjectRaw()->IsLocalActive();
}