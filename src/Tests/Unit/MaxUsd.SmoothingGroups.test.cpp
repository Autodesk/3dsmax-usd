//
// Copyright 2026 Autodesk
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
#include <gtest/gtest.h>

#include <max.h>
#include "TestUtils.h"
#include <MaxUsd/MaxTokens.h>
#include <MaxUsd/MeshConversion/MaxMeshConversionOptions.h>
#include <MaxUsd/MeshConversion/MeshConverter.h>
#include <MaxUsd/MeshConversion/PrimvarMappingOptions.h>
#include <pxr/usd/usdGeom/primvarsAPI.h>

namespace {

// Exports with the given options at the given time and returns the USD mesh at /mesh.
pxr::UsdGeomMesh Export(MaxUsd::MeshFacade& facade, const pxr::UsdStageRefPtr& stage,
	const MaxUsd::MaxMeshConversionOptions& options,
	pxr::UsdTimeCode time = pxr::UsdTimeCode::Default(), bool animated = false)
{
	MaxUsd::MeshConverter converter;
	pxr::UsdGeomMesh usdMesh;
	std::map<MtlID, pxr::VtIntArray> materialIdToFacesMap;
	MaxUsd::MeshConverter::ObjectChannelIntervals intervals;
	converter.ConvertToUSDMesh(facade, stage, pxr::SdfPath("/mesh"), options, usdMesh, time, materialIdToFacesMap, animated, intervals);
	return usdMesh;
}

// Returns the smoothing group primvar (invalid if not authored).
pxr::UsdGeomPrimvar SmGroupPrimvar(const pxr::UsdGeomMesh& mesh)
{
	return pxr::UsdGeomPrimvarsAPI(mesh).GetPrimvar(pxr::MaxUsdPrimvarTokens->smoothingGroups);
}

MaxUsd::MaxMeshConversionOptions NoNormalsOptions()
{
	MaxUsd::MaxMeshConversionOptions options;
	options.SetNormalsMode(MaxUsd::MaxMeshConversionOptions::NormalsMode::None);
	return options;
}

// The concave quad of MeshConversionTest.ConcaveFaceToUsd.
MNMesh CreateConcaveQuad()
{
	MNMesh mesh;
	mesh.setNumFaces(1);
	mesh.setNumVerts(4);
	mesh.V(0)->p = Point3(0, 0, 0);
	mesh.V(1)->p = Point3(0, 1, 0);
	mesh.V(2)->p = Point3(.1f, 0.1f, 0.f); // Makes it concave
	mesh.V(3)->p = Point3(1, 0, 0);
	mesh.F(0)->SetDeg(4);
	mesh.F(0)->vtx[0] = 0;
	mesh.F(0)->vtx[1] = 1;
	mesh.F(0)->vtx[2] = 2;
	mesh.F(0)->vtx[3] = 3;
	mesh.FillInMesh();
	return mesh;
}

const std::vector<DWORD> polyMasks = { 1, 2, 4, 3, 0x80000000, 0 };

} // namespace

TEST(SmoothingGroupsTest, OptionDefaultsToTrue)
{
	MaxUsd::MaxMeshConversionOptions options;
	EXPECT_TRUE(options.GetExportSmoothingGroups());
	options.SetExportSmoothingGroups(false);
	EXPECT_FALSE(options.GetExportSmoothingGroups());

	// Options from a dictionary that predates the key default to true.
	const MaxUsd::MaxMeshConversionOptions legacyOptions{ pxr::VtDictionary{} };
	EXPECT_TRUE(legacyOptions.GetExportSmoothingGroups());
}

TEST(SmoothingGroupsTest, ExportPolyMesh)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = TestUtils::CreateCube(false);
	ASSERT_EQ(cube.numf, 6);
	for (int i = 0; i < 6; ++i)
	{
		cube.F(i)->smGroup = polyMasks[i];
	}

	MaxUsd::MeshFacade facade{ &cube };
	const auto usdMesh = Export(facade, stage, NoNormalsOptions());

	const auto pv = SmGroupPrimvar(usdMesh);
	ASSERT_TRUE(pv.IsDefined());
	EXPECT_EQ(pv.GetTypeName(), pxr::SdfValueTypeNames->UIntArray);
	EXPECT_EQ(pv.GetInterpolation(), pxr::UsdGeomTokens->uniform);
	EXPECT_FALSE(pv.IsIndexed());

	pxr::VtUIntArray values;
	ASSERT_TRUE(pv.Get(&values));
	EXPECT_EQ(values, pxr::VtUIntArray({ 1, 2, 4, 3, 0x80000000, 0 }));
}

TEST(SmoothingGroupsTest, ExportTriMesh)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = TestUtils::CreateCube(false);
	Mesh tri;
	cube.OutToTri(tri);
	for (int i = 0; i < tri.numFaces; ++i)
	{
		tri.faces[i].smGroup = (i % 2) ? 1 : 0x80000001;
	}

	MaxUsd::MeshFacade facade{ &tri };
	const auto usdMesh = Export(facade, stage, NoNormalsOptions());

	const auto pv = SmGroupPrimvar(usdMesh);
	ASSERT_TRUE(pv.IsDefined());
	pxr::VtUIntArray values;
	ASSERT_TRUE(pv.Get(&values));
	ASSERT_EQ(values.size(), static_cast<size_t>(tri.numFaces));
	for (int i = 0; i < tri.numFaces; ++i)
	{
		EXPECT_EQ(values[i], tri.faces[i].smGroup) << "face " << i;
	}
}

TEST(SmoothingGroupsTest, AllZeroAuthorsNothing)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = TestUtils::CreateCube(false);

	MaxUsd::MeshFacade facade{ &cube };
	const auto usdMesh = Export(facade, stage, NoNormalsOptions());

	const auto pv = SmGroupPrimvar(usdMesh);
	EXPECT_FALSE(pv.IsDefined());
	EXPECT_FALSE(pv.HasAuthoredValue());
}

TEST(SmoothingGroupsTest, OptionOffAuthorsNothing)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = TestUtils::CreateCube(false);
	for (int i = 0; i < 6; ++i)
	{
		cube.F(i)->smGroup = polyMasks[i];
	}

	auto options = NoNormalsOptions();
	options.SetExportSmoothingGroups(false);
	MaxUsd::MeshFacade facade{ &cube };
	const auto usdMesh = Export(facade, stage, options);

	const auto pv = SmGroupPrimvar(usdMesh);
	EXPECT_FALSE(pv.IsDefined());
	EXPECT_FALSE(pv.HasAuthoredValue());
}

TEST(SmoothingGroupsTest, AnimatedAllZeroIsAuthored)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = TestUtils::CreateCube(false);

	MaxUsd::MeshFacade facade{ &cube };
	const auto usdMesh = Export(facade, stage, NoNormalsOptions(), pxr::UsdTimeCode(1), /*animated*/ true);

	const auto pv = SmGroupPrimvar(usdMesh);
	ASSERT_TRUE(pv.IsDefined());
	pxr::VtUIntArray values;
	ASSERT_TRUE(pv.Get(&values, pxr::UsdTimeCode(1)));
	EXPECT_EQ(values, pxr::VtUIntArray({ 0, 0, 0, 0, 0, 0 }));

	std::vector<double> times;
	ASSERT_TRUE(pv.GetAttr().GetTimeSamples(&times));
	ASSERT_EQ(times.size(), 1);
	EXPECT_EQ(times[0], 1.0);
}

TEST(SmoothingGroupsTest, SplitFacesKeepMask)
{
	// MakeConvex splits the concave quad in two; both halves keep the mask.
	{
		const auto stage = pxr::UsdStage::CreateInMemory();
		MNMesh quad = CreateConcaveQuad();
		quad.F(0)->smGroup = 5;

		MaxUsd::MeshFacade facade{ &quad };
		const auto usdMesh = Export(facade, stage, NoNormalsOptions());

		pxr::VtIntArray faceVertexCount;
		usdMesh.GetFaceVertexCountsAttr().Get(&faceVertexCount);
		EXPECT_EQ(faceVertexCount.size(), 2);

		const auto pv = SmGroupPrimvar(usdMesh);
		ASSERT_TRUE(pv.IsDefined());
		pxr::VtUIntArray values;
		ASSERT_TRUE(pv.Get(&values));
		EXPECT_EQ(values, pxr::VtUIntArray({ 5, 5 }));
	}

	// Same quad, triangulated before export.
	{
		const auto stage = pxr::UsdStage::CreateInMemory();
		MNMesh quad = CreateConcaveQuad();
		quad.F(0)->smGroup = 5;

		MaxUsd::MeshFacade facade{ &quad };
		facade.Triangulate();
		const auto usdMesh = Export(facade, stage, NoNormalsOptions());

		pxr::VtIntArray faceVertexCount;
		usdMesh.GetFaceVertexCountsAttr().Get(&faceVertexCount);

		const auto pv = SmGroupPrimvar(usdMesh);
		ASSERT_TRUE(pv.IsDefined());
		pxr::VtUIntArray values;
		ASSERT_TRUE(pv.Get(&values));
		EXPECT_EQ(values.size(), faceVertexCount.size());
		for (size_t i = 0; i < values.size(); ++i)
		{
			EXPECT_EQ(values[i], 5u) << "face " << i;
		}
	}
}
