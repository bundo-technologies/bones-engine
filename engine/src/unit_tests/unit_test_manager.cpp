// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "unit_test_manager.h"
#include <engine/debug/debug.h>
#include <engine/math/vector2.h>
#include <engine/math/vector2_int.h>
#include <engine/math/vector3.h>
#include <engine/math/vector4.h>

namespace
{
	int g_failedCount = 0;
}

bool UnitTestManager::StartAllTests()
{
	g_failedCount = 0;
	Debug::Print("------ Unit Tests ------", true);

	//------------------------------------------------------------------ Test vectors
	{
		VectorAddTest addVectorTest = VectorAddTest("Vectors Additions");
		TryTest(addVectorTest);

		VectorMinusTest minusVectorTest = VectorMinusTest("Vectors Subtractions");
		TryTest(minusVectorTest);

		VectorMultiplyTest multiplyVectorTest = VectorMultiplyTest("Vectors Multiplications");
		TryTest(multiplyVectorTest);

		VectorDivideTest divideVectorTest = VectorDivideTest("Vectors Divisions");
		TryTest(divideVectorTest);

		VectorNormalizeTest normalizeVectorTest = VectorNormalizeTest("Vectors Normalizations");
		TryTest(normalizeVectorTest);
	}

	//------------------------------------------------------------------ Test transform
	{
		TransformSetPositionTest transformSetPositionTest = TransformSetPositionTest("Transform Set Position");
		TryTest(transformSetPositionTest);

		TransformSetRotationTest transformSetRotationTest = TransformSetRotationTest("Transform Set Rotation");
		TryTest(transformSetRotationTest);

		TransformSetScaleTest transformSetScaleTest = TransformSetScaleTest("Transform Set Scale");
		TryTest(transformSetScaleTest);
	}

	//------------------------------------------------------------------ Test color
	{
		ColorConstructorTest colorConstructorTest = ColorConstructorTest("Color Constructor");
		TryTest(colorConstructorTest);

		ColorSetTest colorSetTest = ColorSetTest("Color Set");
		TryTest(colorSetTest);
	}

	//------------------------------------------------------------------ Test Event System
	{
		EventSystemTest eventSystemTest = EventSystemTest("Event System");
		TryTest(eventSystemTest);
	}

	//------------------------------------------------------------------ Test InternalMath
	{
		MathBasicTest mathBasicTest = MathBasicTest("InternalMath Basics");
		TryTest(mathBasicTest);

		MathMatrixTest mathMatrixTest = MathMatrixTest("InternalMath Matrice");
		TryTest(mathMatrixTest);
	}

	//------------------------------------------------------------------ Asset Manager
	{
		AssetManagerTest assetManagerTest = AssetManagerTest("Asset Manager");
		TryTest(assetManagerTest);
	}

	//------------------------------------------------------------------ ClassRegistry Test
	{
		ClassRegistryAddComponentFromNameTest classRegistryAddComponentFromNameTest = ClassRegistryAddComponentFromNameTest("Class Registry Add Component From Name");
		TryTest(classRegistryAddComponentFromNameTest);

		ClassRegistryGetComponentNamesTest classRegistryGetComponentNamesTest = ClassRegistryGetComponentNamesTest("Class Registry Get Component Names");
		TryTest(classRegistryGetComponentNamesTest);
	}

	//------------------------------------------------------------------ Unique Id
	{
		UniqueIdTest uniqueIdTest = UniqueIdTest("Unique Id");
		TryTest(uniqueIdTest);
	}

	//------------------------------------------------------------------ Benchmark
	{
		BenchmarkTest benchmarkTest = BenchmarkTest("Benchmark");
		TryTest(benchmarkTest);
	}

	//------------------------------------------------------------------ Endian
	{
		EndianCheckTest endianCheckTest = EndianCheckTest("Endian Check");
		TryTest(endianCheckTest);

		EndianSwapTest endianSwapTest = EndianSwapTest("Endian Swap");
		TryTest(endianSwapTest);
	}

	//------------------------------------------------------------------ Reflection
	{
		ReflectiveToJsonToReflectiveTest reflectiveToJsonToReflectiveTest = ReflectiveToJsonToReflectiveTest("Reflective ToJson To Reflective");
		TryTest(reflectiveToJsonToReflectiveTest);
	}

	//------------------------------------------------------------------ Vertex Descriptor
	{
		VertexDescriptorFloatTest vertexDescriptorFloatTest = VertexDescriptorFloatTest("Vertex Descriptor float Check");
		TryTest(vertexDescriptorFloatTest);

		VertexDescriptor16BitsTest vertexDescriptor16BitsTest = VertexDescriptor16BitsTest("Vertex Descriptor 16 bits Check");
		TryTest(vertexDescriptor16BitsTest);

		VertexDescriptor8BitsTest vertexDescriptor8BitsTest = VertexDescriptor8BitsTest("Vertex Descriptor 8 bits Check");
		TryTest(vertexDescriptor8BitsTest);

		VertexDescriptorWrongTest vertexDescriptorWrongTest = VertexDescriptorWrongTest("Vertex Descriptor wrong usage");
		TryTest(vertexDescriptorWrongTest);

		VertexDescriptorGetVertexElementSizeTest vertexDescriptorGetVertexElementSizeTest = VertexDescriptorGetVertexElementSizeTest("Vertex Descriptor GetVertexElementSizeTest");
		TryTest(vertexDescriptorGetVertexElementSizeTest);
	}

	//------------------------------------------------------------------ Renderer contract
	{
#if !defined(__PS3__)
		RendererContractTest rendererContractTest = RendererContractTest("Renderer Contract");
		TryTest(rendererContractTest);

		RendererContractResourcesTest rendererContractResourcesTest = RendererContractResourcesTest("Renderer Contract Resources");
		TryTest(rendererContractResourcesTest);

		RendererResourcesTest rendererResourcesTest = RendererResourcesTest("Renderer Resources");
		TryTest(rendererResourcesTest);
#endif

#if defined(BONES_VULKAN)
		RendererContractVulkanTest rendererContractVulkanTest = RendererContractVulkanTest("Renderer Contract (Vulkan)");
		TryTest(rendererContractVulkanTest);

		RendererContractResourcesVulkanTest rendererContractResourcesVulkanTest = RendererContractResourcesVulkanTest("Renderer Contract Resources (Vulkan)");
		TryTest(rendererContractResourcesVulkanTest);

		RendererSceneVulkanTest rendererSceneVulkanTest = RendererSceneVulkanTest("Renderer Scene (Vulkan)");
		TryTest(rendererSceneVulkanTest);
#endif
	}

#if defined(EDITOR)
	//------------------------------------------------------------------ Editor Commands
	{
		AddComponentCommandTest addComponentCommandTest = AddComponentCommandTest("Add Component Command");
		TryTest(addComponentCommandTest);

		CreateEmptyGameObjectCommandTest createEmptyGameObjectCommandTest = CreateEmptyGameObjectCommandTest("Create Empty GameObject Command");
		TryTest(createEmptyGameObjectCommandTest);

		CreateChildGameObjectCommandTest createChildGameObjectCommandTest = CreateChildGameObjectCommandTest("Create Child GameObject Command");
		TryTest(createChildGameObjectCommandTest);

		CreateParentGameObjectCommandTest createParentGameObjectCommandTest = CreateParentGameObjectCommandTest("Create Parent GameObject Command");
		TryTest(createParentGameObjectCommandTest);

		MoveGameObjectCommandTest moveGameObjectCommandTest = MoveGameObjectCommandTest("Move GameObject Command");
		TryTest(moveGameObjectCommandTest);

		DeleteComponentCommandTest deleteComponentCommandTest = DeleteComponentCommandTest("Delete Component Command");
		TryTest(deleteComponentCommandTest);

		DeleteGameObjectCommandTest deleteGameObjectCommandTest = DeleteGameObjectCommandTest("Delete GameObject Command");
		TryTest(deleteGameObjectCommandTest);

		ModifyReflectiveCommandTest modifyReflectiveCommandTest = ModifyReflectiveCommandTest("Modify Reflective Command");
		TryTest(modifyReflectiveCommandTest);

		ModifyInspectorChangeValueCommandTest modifyInspectorChangeValueCommandTest = ModifyInspectorChangeValueCommandTest("Modify Inspector Change Value Command");
		TryTest(modifyInspectorChangeValueCommandTest);

		CommandManagerHistoryTest commandManagerHistoryTest = CommandManagerHistoryTest("Command Manager History");
		TryTest(commandManagerHistoryTest);

		EditorSelectionChangedTest editorSelectionChangedTest = EditorSelectionChangedTest("Editor Selection Changed");
		TryTest(editorSelectionChangedTest);

		EditorMoveGameObjectTest editorMoveGameObjectTest = EditorMoveGameObjectTest("Editor Move GameObject");
		TryTest(editorMoveGameObjectTest);

		DebugHistoryTest debugHistoryTest = DebugHistoryTest("Debug History");
		TryTest(debugHistoryTest);
	}
#endif

	Debug::Print("------ Unit Tests finished! ------", true);

	if (g_failedCount > 0)
	{
		Debug::PrintError("------ Unit Tests failed: " + std::to_string(g_failedCount) + " ------", true);
		return false;
	}

	return true;
}

bool UnitTestManager::TryTest(UnitTest& test)
{
	std::string errorOut = "";
	const bool testResult = test.Start(errorOut);
	if (testResult)
	{
		Debug::Print(test.GetName() + " Test Passed", true);
	}
	else
	{
		g_failedCount++;
		if (errorOut.empty())
		{
			Debug::PrintError(test.GetName() + " Test Failed", true);
		}
		else
		{
			Debug::PrintError(test.GetName() + " Test:\n" + errorOut.substr(0, errorOut.size() - 1), true); // substr to remove the last \n
		}
	}
	return testResult;
}

int UnitTestManager::GetFailedCount()
{
	return g_failedCount;
}
