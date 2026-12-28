//
//  intermediate_data_test.cpp
//  generator_tool
//
//  Created by Sergey Yershov on 20.08.15.
//  Copyright (c) 2015 maps.me. All rights reserved.
//

#include "testing/testing.hpp"

#include "generator/generate_info.hpp"
#include "generator/intermediate_data.hpp"
#include "generator/intermediate_elements.hpp"

#include "platform/platform.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"
#include "platform/platform_tests_support/scoped_file.hpp"

#include "coding/reader.hpp"
#include "coding/writer.hpp"

#include "base/file_name_utils.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace intermediate_data_test
{
UNIT_TEST(Intermediate_Data_empty_way_element_save_load_test)
{
  WayElement e1(1 /* fake osm id */);

  using TBuffer = std::vector<uint8_t>;
  TBuffer buffer;
  MemWriter<TBuffer> w(buffer);

  e1.Write(w);

  MemReader r(buffer.data(), buffer.size());

  WayElement e2(1 /* fake osm id */);

  e2.Read(r);

  TEST_EQUAL(e2.m_nodes.size(), 0, ());
}

UNIT_TEST(Intermediate_Data_way_element_save_load_test)
{
  std::vector<uint64_t> testData = {0, 1, 2, 3, 0xFFFFFFFF, 0xFFFFFFFFFFFFFFFF};

  WayElement e1(1 /* fake osm id */);

  e1.m_nodes = testData;

  using TBuffer = std::vector<uint8_t>;
  TBuffer buffer;
  MemWriter<TBuffer> w(buffer);

  e1.Write(w);

  MemReader r(buffer.data(), buffer.size());

  WayElement e2(1 /* fake osm id */);

  e2.Read(r);

  TEST_EQUAL(e2.m_nodes, testData, ());
}

UNIT_TEST(Intermediate_Data_relation_element_save_load_test)
{
  std::vector<RelationElement::Member> testData = {{1, "inner"}, {2, "outer"}, {3, "unknown"}, {4, "inner role"}};

  RelationElement e1;

  e1.m_nodes = testData;
  e1.m_ways = testData;

  e1.m_tags.emplace("key1", "value1");
  e1.m_tags.emplace("key2", "value2");
  e1.m_tags.emplace("key3", "value3");
  e1.m_tags.emplace("key4", "value4");

  using TBuffer = std::vector<uint8_t>;
  TBuffer buffer;
  MemWriter<TBuffer> w(buffer);

  e1.Write(w);

  MemReader r(buffer.data(), buffer.size());

  RelationElement e2;

  e2.m_nodes.emplace_back(30, "000unknown");
  e2.m_nodes.emplace_back(40, "000inner role");
  e2.m_ways.emplace_back(10, "000inner");
  e2.m_ways.emplace_back(20, "000outer");
  e2.m_tags.emplace("key1old", "value1old");
  e2.m_tags.emplace("key2old", "value2old");

  e2.Read(r);

  TEST_EQUAL(e2.m_nodes, testData, ());
  TEST_EQUAL(e2.m_ways, testData, ());

  TEST_EQUAL(e2.m_tags.size(), 4, ());
  TEST_EQUAL(e2.m_tags["key1"], "value1", ());
  TEST_EQUAL(e2.m_tags["key2"], "value2", ());
  TEST_EQUAL(e2.m_tags["key3"], "value3", ());
  TEST_EQUAL(e2.m_tags["key4"], "value4", ());

  TEST_NOT_EQUAL(e2.m_tags["key1old"], "value1old", ());
  TEST_NOT_EQUAL(e2.m_tags["key2old"], "value2old", ());
}

UNIT_TEST(Intermediate_Data_map_point_storage_empty_test)
{
  using namespace generator::cache;
  using namespace platform::tests_support;

  std::string const dirName = "map_point_storage_empty_test";
  ScopedDir const scopedDir(dirName);
  std::string const basePath = base::JoinPath(GetPlatform().WritableDir(), dirName, "nodes.dat");
  ScopedFile const cleanup(base::JoinPath(dirName, "nodes.dat.short"), ScopedFile::Mode::DoNotCreate);

  {
    auto writer = CreatePointStorageWriter(feature::GenerateInfo::NodeStorageType::Index, basePath);
    TEST_EQUAL(writer->GetNumProcessedPoints(), 0, ());
  }

  auto reader = CreatePointStorageReader(feature::GenerateInfo::NodeStorageType::Index, basePath);
  double lat = 0.0;
  double lon = 0.0;
  TEST(!reader->GetPoint(0, lat, lon), ());
  TEST(!reader->GetPoint(42, lat, lon), ());
}

UNIT_TEST(Intermediate_Data_map_point_storage_sorted_multiblock_test)
{
  using namespace generator::cache;
  using namespace platform::tests_support;

  std::string const dirName = "map_point_storage_sorted_test";
  ScopedDir const scopedDir(dirName);
  std::string const basePath = base::JoinPath(GetPlatform().WritableDir(), dirName, "nodes.dat");
  ScopedFile const cleanup(base::JoinPath(dirName, "nodes.dat.short"), ScopedFile::Mode::DoNotCreate);

  // Span multiple 256-entry (4 KiB) blocks with realistic 64-bit OSM node IDs.
  constexpr size_t kNumPoints = 600;
  constexpr uint64_t kBaseId = 10'000'000'000ULL;
  {
    auto writer = CreatePointStorageWriter(feature::GenerateInfo::NodeStorageType::Index, basePath);
    for (size_t i = 0; i < kNumPoints; ++i)
    {
      uint64_t const id = kBaseId + i * 3;
      double const lat = 47.0 + static_cast<double>(i) * 0.001;
      double const lon = 8.0 + static_cast<double>(i) * 0.001;
      writer->AddPoint(id, lat, lon);
    }
    TEST_EQUAL(writer->GetNumProcessedPoints(), kNumPoints, ());
  }

  auto reader = CreatePointStorageReader(feature::GenerateInfo::NodeStorageType::Index, basePath);
  double lat = 0.0;
  double lon = 0.0;

  // Missing IDs below minimum and above maximum.
  TEST(!reader->GetPoint(0, lat, lon), ());
  TEST(!reader->GetPoint(kBaseId - 1, lat, lon), ());
  TEST(!reader->GetPoint(kBaseId + kNumPoints * 3, lat, lon), ());

  for (size_t i = 0; i < kNumPoints; ++i)
  {
    uint64_t const id = kBaseId + i * 3;
    double const expectedLat = 47.0 + static_cast<double>(i) * 0.001;
    double const expectedLon = 8.0 + static_cast<double>(i) * 0.001;
    TEST(reader->GetPoint(id, lat, lon), (i, id));
    TEST_ALMOST_EQUAL_ABS(lat, expectedLat, 2e-7, (i, id));
    TEST_ALMOST_EQUAL_ABS(lon, expectedLon, 2e-7, (i, id));

    // Gap IDs between entries (including right across block boundaries 255/256 and 511/512).
    TEST(!reader->GetPoint(id + 1, lat, lon), (i, id + 1));
    TEST(!reader->GetPoint(id + 2, lat, lon), (i, id + 2));
  }
}

UNIT_TEST(Intermediate_Data_map_point_storage_unsorted_test)
{
  using namespace generator::cache;
  using namespace platform::tests_support;

  std::string const dirName = "map_point_storage_unsorted_test";
  ScopedDir const scopedDir(dirName);
  std::string const basePath = base::JoinPath(GetPlatform().WritableDir(), dirName, "nodes.dat");
  ScopedFile const cleanup(base::JoinPath(dirName, "nodes.dat.short"), ScopedFile::Mode::DoNotCreate);

  struct Node
  {
    uint64_t id;
    double lat;
    double lon;
  };
  std::vector<Node> const nodes = {
      {500, 48.1351, 11.5820},
      {10, 52.5200, 13.4050},
      {1000, 47.3769, 8.5417},
      {250, 48.2082, 16.3738},
      {1, 48.7758, 9.1829},
  };

  {
    auto writer = CreatePointStorageWriter(feature::GenerateInfo::NodeStorageType::Index, basePath);
    for (auto const & n : nodes)
      writer->AddPoint(n.id, n.lat, n.lon);
    TEST_EQUAL(writer->GetNumProcessedPoints(), nodes.size(), ());
  }

  auto reader = CreatePointStorageReader(feature::GenerateInfo::NodeStorageType::Index, basePath);
  double lat = 0.0;
  double lon = 0.0;
  for (auto const & n : nodes)
  {
    TEST(reader->GetPoint(n.id, lat, lon), (n.id));
    TEST_ALMOST_EQUAL_ABS(lat, n.lat, 2e-7, (n.id));
    TEST_ALMOST_EQUAL_ABS(lon, n.lon, 2e-7, (n.id));
  }
  TEST(!reader->GetPoint(0, lat, lon), ());
  TEST(!reader->GetPoint(251, lat, lon), ());
  TEST(!reader->GetPoint(1001, lat, lon), ());
}
}  // namespace intermediate_data_test
