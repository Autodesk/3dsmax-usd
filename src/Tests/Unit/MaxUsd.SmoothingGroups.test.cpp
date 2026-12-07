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

#include <limits>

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

// Defines /mesh with the given topology.
pxr::UsdGeomMesh AuthorMesh(const pxr::UsdStageRefPtr& stage,
	const pxr::VtVec3fArray& points, const pxr::VtIntArray& counts, const pxr::VtIntArray& indices)
{
	auto mesh = pxr::UsdGeomMesh::Define(stage, pxr::SdfPath("/mesh"));
	mesh.CreatePointsAttr().Set(points);
	mesh.CreateFaceVertexCountsAttr().Set(counts);
	mesh.CreateFaceVertexIndicesAttr().Set(indices);
	return mesh;
}

// Defines /mesh as two triangles sharing an edge.
pxr::UsdGeomMesh AuthorTwoTriangles(const pxr::UsdStageRefPtr& stage)
{
	return AuthorMesh(stage,
		{ { 0.f, 0.f, 0.f }, { 1.f, 0.f, 0.f }, { 1.f, 1.f, 0.f }, { 0.f, 1.f, 0.f } },
		{ 3, 3 }, { 0, 1, 2, 0, 2, 3 });
}

// Creates the smoothing group primvar on the mesh with the given type and interpolation.
pxr::UsdGeomPrimvar CreateSmGroupPrimvar(const pxr::UsdGeomMesh& mesh,
	const pxr::SdfValueTypeName& type, const pxr::TfToken& interpolation)
{
	return pxr::UsdGeomPrimvarsAPI(mesh).CreatePrimvar(pxr::MaxUsdPrimvarTokens->smoothingGroups, type, interpolation);
}

// Imports the USD mesh into `maxMesh` with default primvar mapping options.
void Import(const pxr::UsdGeomMesh& usdMesh, MNMesh& maxMesh)
{
	MaxUsd::MeshConverter converter;
	std::map<int, std::string> channelNames;
	converter.ConvertToMNMesh(usdMesh, maxMesh, MaxUsd::PrimvarMappingOptions{}, channelNames);
}

// A cube with the poly masks assigned, one per face.
MNMesh CreateMaskedCube()
{
	MNMesh cube = TestUtils::CreateCube(false);
	for (int i = 0; i < 6; ++i)
	{
		cube.F(i)->smGroup = polyMasks[i];
	}
	return cube;
}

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
	ASSERT_EQ(times.size(), 1u);
	EXPECT_EQ(times[0], 1.0);
}

TEST(SmoothingGroupsTest, AnimatedZeroThenMasksKeepsEarlyZeros)
{
	// Without the all-zero sample at time 1, the time 2 masks would be held back to time 1.
	const auto stage = pxr::UsdStage::CreateInMemory();

	MNMesh zeroCube = TestUtils::CreateCube(false);
	MaxUsd::MeshFacade zeroFacade{ &zeroCube };
	Export(zeroFacade, stage, NoNormalsOptions(), pxr::UsdTimeCode(1), /*animated*/ true);

	MNMesh maskedCube = CreateMaskedCube();
	MaxUsd::MeshFacade maskedFacade{ &maskedCube };
	const auto usdMesh = Export(maskedFacade, stage, NoNormalsOptions(), pxr::UsdTimeCode(2), /*animated*/ true);

	const auto pv = SmGroupPrimvar(usdMesh);
	ASSERT_TRUE(pv.IsDefined());

	pxr::VtUIntArray atOne;
	ASSERT_TRUE(pv.Get(&atOne, pxr::UsdTimeCode(1)));
	ASSERT_EQ(atOne.size(), 6u);
	for (size_t i = 0; i < atOne.size(); ++i)
	{
		EXPECT_EQ(atOne[i], 0u) << "time 1, face " << i;
	}

	pxr::VtUIntArray atTwo;
	ASSERT_TRUE(pv.Get(&atTwo, pxr::UsdTimeCode(2)));
	ASSERT_EQ(atTwo.size(), polyMasks.size());
	for (size_t i = 0; i < atTwo.size(); ++i)
	{
		EXPECT_EQ(atTwo[i], polyMasks[i]) << "time 2, face " << i;
	}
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
		EXPECT_EQ(faceVertexCount.size(), 2u);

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

TEST(SmoothingGroupsTest, RoundTripPolyMesh)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = CreateMaskedCube();
	ASSERT_EQ(cube.numf, 6);

	MaxUsd::MeshFacade facade{ &cube };
	const auto usdMesh = Export(facade, stage, NoNormalsOptions());

	MNMesh reimported;
	Import(usdMesh, reimported);
	ASSERT_EQ(reimported.FNum(), 6);
	for (int i = 0; i < 6; ++i)
	{
		EXPECT_EQ(reimported.F(i)->smGroup, polyMasks[i]) << "face " << i;
	}
}

TEST(SmoothingGroupsTest, RoundTripTriMesh)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = TestUtils::CreateCube(false);
	Mesh tri;
	cube.OutToTri(tri);
	ASSERT_EQ(tri.numFaces, 12);
	const std::vector<DWORD> triMasks = { 0, 1, 2, 4, 3, 0x80000000, 0x80000001, 7, 0x10, 0xFFFFFFFF, 0x100, 0 };
	for (int i = 0; i < tri.numFaces; ++i)
	{
		tri.faces[i].smGroup = triMasks[i];
	}

	// Same settings as ExportTriMesh: one USD face per Max triangle, in order.
	MaxUsd::MeshFacade facade{ &tri };
	const auto usdMesh = Export(facade, stage, NoNormalsOptions());
	pxr::VtIntArray faceVertexCount;
	ASSERT_TRUE(usdMesh.GetFaceVertexCountsAttr().Get(&faceVertexCount));
	ASSERT_EQ(faceVertexCount.size(), triMasks.size());

	MNMesh reimported;
	Import(usdMesh, reimported);
	ASSERT_EQ(reimported.FNum(), tri.numFaces);
	for (int i = 0; i < tri.numFaces; ++i)
	{
		EXPECT_EQ(reimported.F(i)->smGroup, triMasks[i]) << "face " << i;
	}
}

TEST(SmoothingGroupsTest, RoundTripWithNormals)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = CreateMaskedCube();

	MaxUsd::MaxMeshConversionOptions options;
	options.SetNormalsMode(MaxUsd::MaxMeshConversionOptions::NormalsMode::AsPrimvar);
	MaxUsd::MeshFacade facade{ &cube };
	const auto usdMesh = Export(facade, stage, options);

	MNMesh reimported;
	Import(usdMesh, reimported);
	ASSERT_EQ(reimported.FNum(), 6);
	for (int i = 0; i < 6; ++i)
	{
		EXPECT_EQ(reimported.F(i)->smGroup, polyMasks[i]) << "face " << i;
	}
	// Explicit normals are still imported.
	EXPECT_NE(reimported.GetSpecifiedNormals(), nullptr);
}

TEST(SmoothingGroupsTest, ImportWithoutPrimvar)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = CreateMaskedCube();

	auto options = NoNormalsOptions();
	options.SetExportSmoothingGroups(false);
	MaxUsd::MeshFacade facade{ &cube };
	const auto usdMesh = Export(facade, stage, options);

	MNMesh reimported;
	Import(usdMesh, reimported);
	ASSERT_EQ(reimported.FNum(), 6);
	for (int i = 0; i < reimported.FNum(); ++i)
	{
		EXPECT_EQ(reimported.F(i)->smGroup, 0u) << "face " << i;
	}
}

TEST(SmoothingGroupsTest, ImportSkipsDegenerateFaces)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	const auto usdMesh = AuthorMesh(stage,
		{ { 0.f, 0.f, 0.f }, { 1.f, 0.f, 0.f }, { 1.f, 1.f, 0.f }, { 2.f, 0.f, 0.f }, { 2.f, 1.f, 0.f } },
		{ 3, 2, 3 }, { 0, 1, 2, 0, 1, 2, 3, 4 });
	CreateSmGroupPrimvar(usdMesh, pxr::SdfValueTypeNames->UIntArray, pxr::UsdGeomTokens->uniform)
		.Set(pxr::VtUIntArray({ 7, 9, 11 }));

	MNMesh reimported;
	Import(usdMesh, reimported);
	ASSERT_EQ(reimported.FNum(), 2);
	EXPECT_EQ(reimported.F(0)->smGroup, 7u);
	EXPECT_EQ(reimported.F(1)->smGroup, 11u);
}

TEST(SmoothingGroupsTest, ImportIndexedPrimvar)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	const auto usdMesh = AuthorTwoTriangles(stage);
	auto pv = CreateSmGroupPrimvar(usdMesh, pxr::SdfValueTypeNames->UIntArray, pxr::UsdGeomTokens->uniform);
	pv.Set(pxr::VtUIntArray({ 8, 16 }));
	pv.SetIndices(pxr::VtIntArray({ 1, 0 }));

	MNMesh reimported;
	Import(usdMesh, reimported);
	ASSERT_EQ(reimported.FNum(), 2);
	EXPECT_EQ(reimported.F(0)->smGroup, 16u);
	EXPECT_EQ(reimported.F(1)->smGroup, 8u);
}

TEST(SmoothingGroupsTest, ImportIntArrayPrimvar)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	const auto usdMesh = AuthorTwoTriangles(stage);
	CreateSmGroupPrimvar(usdMesh, pxr::SdfValueTypeNames->IntArray, pxr::UsdGeomTokens->uniform)
		.Set(pxr::VtIntArray({ 3, std::numeric_limits<int>::min() }));

	MNMesh reimported;
	Import(usdMesh, reimported);
	ASSERT_EQ(reimported.FNum(), 2);
	EXPECT_EQ(reimported.F(0)->smGroup, 3u);
	EXPECT_EQ(reimported.F(1)->smGroup, 0x80000000u);
}

TEST(SmoothingGroupsTest, ImportRejectsBadPrimvar)
{
	const auto expectNoGroups = [](const pxr::UsdGeomMesh& usdMesh, const char* label) {
		MNMesh reimported;
		Import(usdMesh, reimported);
		ASSERT_EQ(reimported.FNum(), 2) << label;
		EXPECT_EQ(reimported.F(0)->smGroup, 0u) << label;
		EXPECT_EQ(reimported.F(1)->smGroup, 0u) << label;
	};

	// (a) Length mismatch.
	{
		const auto stage = pxr::UsdStage::CreateInMemory();
		const auto usdMesh = AuthorTwoTriangles(stage);
		CreateSmGroupPrimvar(usdMesh, pxr::SdfValueTypeNames->UIntArray, pxr::UsdGeomTokens->uniform)
			.Set(pxr::VtUIntArray({ 1, 2, 4 }));
		expectNoGroups(usdMesh, "length mismatch");
	}

	// (b) Wrong interpolation.
	{
		const auto stage = pxr::UsdStage::CreateInMemory();
		const auto usdMesh = AuthorTwoTriangles(stage);
		CreateSmGroupPrimvar(usdMesh, pxr::SdfValueTypeNames->UIntArray, pxr::UsdGeomTokens->vertex)
			.Set(pxr::VtUIntArray({ 1, 2 }));
		expectNoGroups(usdMesh, "vertex interpolation");
	}

	// (c) Unsupported type.
	{
		const auto stage = pxr::UsdStage::CreateInMemory();
		const auto usdMesh = AuthorTwoTriangles(stage);
		CreateSmGroupPrimvar(usdMesh, pxr::SdfValueTypeNames->FloatArray, pxr::UsdGeomTokens->uniform)
			.Set(pxr::VtFloatArray({ 1.f, 2.f }));
		expectNoGroups(usdMesh, "float array");
	}
}

TEST(SmoothingGroupsTest, NotImportedAsMapChannel)
{
	const auto stage = pxr::UsdStage::CreateInMemory();
	MNMesh cube = CreateMaskedCube();

	MaxUsd::MeshFacade facade{ &cube };
	const auto usdMesh = Export(facade, stage, NoNormalsOptions());
	ASSERT_TRUE(SmGroupPrimvar(usdMesh).IsDefined());

	MaxUsd::PrimvarMappingOptions opts;
	opts.SetImportUnmappedPrimvars(true);
	MaxUsd::MeshConverter converter;
	MNMesh reimported;
	std::map<int, std::string> channelNames;
	converter.ConvertToMNMesh(usdMesh, reimported, opts, channelNames);

	for (const auto& entry : channelNames)
	{
		EXPECT_NE(entry.second, "maxUsd:smoothingGroups") << "channel " << entry.first;
	}
	ASSERT_EQ(reimported.FNum(), 6);
	for (int i = 0; i < 6; ++i)
	{
		EXPECT_EQ(reimported.F(i)->smGroup, polyMasks[i]) << "face " << i;
	}
}

TEST(SmoothingGroupsTest, IntPrimvarNotImportedAsMapChannel)
{
	// Same as NotImportedAsMapChannel, but with the int[] form of the primvar, which the importer also accepts.
	const auto stage = pxr::UsdStage::CreateInMemory();
	const auto usdMesh = AuthorTwoTriangles(stage);
	CreateSmGroupPrimvar(usdMesh, pxr::SdfValueTypeNames->IntArray, pxr::UsdGeomTokens->uniform)
		.Set(pxr::VtIntArray({ 6, std::numeric_limits<int>::min() }));

	MaxUsd::PrimvarMappingOptions opts;
	opts.SetImportUnmappedPrimvars(true);
	MaxUsd::MeshConverter converter;
	MNMesh reimported;
	std::map<int, std::string> channelNames;
	converter.ConvertToMNMesh(usdMesh, reimported, opts, channelNames);

	for (const auto& entry : channelNames)
	{
		EXPECT_NE(entry.second, "maxUsd:smoothingGroups") << "channel " << entry.first;
	}
	ASSERT_EQ(reimported.FNum(), 2);
	EXPECT_EQ(reimported.F(0)->smGroup, 6u);
	EXPECT_EQ(reimported.F(1)->smGroup, 0x80000000u);
}
