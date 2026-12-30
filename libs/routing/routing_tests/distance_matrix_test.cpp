#include "routing/distance_matrix.hpp"
#include "routing/ruler_router.hpp"

#include "geometry/mercator.hpp"

#include "testing/testing.hpp"

#include <cmath>
#include <vector>

namespace distance_matrix_test {
    using namespace routing;

    UNIT_TEST(GeodesicDistanceMatrix_Empty) {
        std::vector<ms::LatLon> const stops;
        auto const result = CalculateGeodesicDistanceMatrix(stops);

        TEST_EQUAL(result.Size(), 0, ());
        TEST(result.m_isComplete, ());
        TEST(result.m_distancesMeters.empty(), ());
        TEST(result.m_durationsSeconds.empty(), ());
    }

    UNIT_TEST(GeodesicDistanceMatrix_SinglePoint) {
        std::vector<ms::LatLon> const stops = {ms::LatLon(52.5200, 13.4050)};  // Berlin
        auto const result = CalculateGeodesicDistanceMatrix(stops);

        TEST_EQUAL(result.Size(), 1, ());
        TEST(result.m_isComplete, ());
        TEST_EQUAL(result.m_distancesMeters[0][0], 0.0, ());
        TEST_EQUAL(result.m_durationsSeconds[0][0], 0.0, ());
    }

    UNIT_TEST(GeodesicDistanceMatrix_MultiplePoints) {
        // Berlin, Munich, Hamburg
        std::vector<ms::LatLon> const stops = {
                ms::LatLon(52.5200, 13.4050),  // 0: Berlin
                ms::LatLon(48.1351, 11.5820),  // 1: Munich
                ms::LatLon(53.5511, 9.9937)    // 2: Hamburg
        };

        double const speedKmph = 100.0;
        auto const result = CalculateGeodesicDistanceMatrix(stops, speedKmph);

        TEST_EQUAL(result.Size(), 3, ());
        TEST(result.m_isComplete, ());

        // Check diagonal elements (distance to self is 0)
        for (size_t i = 0; i < 3; ++i) {
            TEST_EQUAL(result.m_distancesMeters[i][i], 0.0, ());
            TEST_EQUAL(result.m_durationsSeconds[i][i], 0.0, ());
        }

        // Check symmetry and non-zero distances
        for (size_t i = 0; i < 3; ++i) {
            for (size_t j = 0; j < 3; ++j) {
                TEST_ALMOST_EQUAL_ABS(result.m_distancesMeters[i][j],
                                      result.m_distancesMeters[j][i], 1e-6, ());
                TEST_ALMOST_EQUAL_ABS(result.m_durationsSeconds[i][j],
                                      result.m_durationsSeconds[j][i], 1e-6, ());

                if (i != j) {
                    TEST_GREATER(result.m_distancesMeters[i][j], 0.0, (i, j));
                    TEST_GREATER(result.m_durationsSeconds[i][j], 0.0, (i, j));
                }
            }
        }

        // Distance Berlin -> Munich is approximately 504 km (~504,000 meters)
        double const berlinMunichDist = result.m_distancesMeters[0][1];
        TEST_GREATER(berlinMunichDist, 450000.0, ());
        TEST_LESS(berlinMunichDist, 550000.0, ());

        // Duration at 100 km/h: duration (seconds) = distance (meters) / (100 / 3.6)
        double const expectedDurationSec = berlinMunichDist / (100.0 / 3.6);
        TEST_ALMOST_EQUAL_ABS(result.m_durationsSeconds[0][1], expectedDurationSec, 1e-3, ());

        // Triangle inequality: d(0, 1) <= d(0, 2) + d(2, 1)
        TEST_LESS_OR_EQUAL(result.m_distancesMeters[0][1],
                           result.m_distancesMeters[0][2] + result.m_distancesMeters[2][1], ());
    }

    UNIT_TEST(GeodesicDistanceMatrix_MercatorPoints) {
        std::vector<m2::PointD> const mercatorStops = {
                mercator::FromLatLon(52.5200, 13.4050),
                mercator::FromLatLon(48.1351, 11.5820)
        };

        auto const result = CalculateGeodesicDistanceMatrix(mercatorStops, 60.0);
        TEST_EQUAL(result.Size(), 2, ());
        TEST(result.m_isComplete, ());
        TEST_EQUAL(result.m_distancesMeters[0][0], 0.0, ());
        TEST_GREATER(result.m_distancesMeters[0][1], 0.0, ());
    }

    UNIT_TEST(CalculateDistanceMatrix_CustomCalculator) {
        std::vector<ms::LatLon> const stops = {
                ms::LatLon(52.5200, 13.4050),
                ms::LatLon(48.1351, 11.5820)
        };

        // Custom calculator that returns double the geodesic distance and fixed duration 100s
        PairDistanceCalculator customCalc = [](ms::LatLon const &from, ms::LatLon const &to) {
            double const d = ms::DistanceOnEarth(from, to);
            return std::make_pair(d * 2.0, 100.0);
        };

        auto const result = CalculateDistanceMatrix(stops, customCalc);
        TEST_EQUAL(result.Size(), 2, ());
        TEST(result.m_isComplete, ());
        TEST_EQUAL(result.m_distancesMeters[0][0], 0.0, ());
        TEST_EQUAL(result.m_durationsSeconds[0][0], 0.0, ());

        double const expectedGeodesic = ms::DistanceOnEarth(stops[0], stops[1]);
        TEST_ALMOST_EQUAL_ABS(result.m_distancesMeters[0][1], expectedGeodesic * 2.0, 1e-6, ());
        TEST_EQUAL(result.m_durationsSeconds[0][1], 100.0, ());
    }

    UNIT_TEST(CalculateRoadDistanceMatrix_Router) {
        std::vector<ms::LatLon> const stops = {
                ms::LatLon(52.5200, 13.4050),
                ms::LatLon(48.1351, 11.5820)
        };
        RulerRouter router;
        auto const result = CalculateRoadDistanceMatrix(router, stops);
        TEST_EQUAL(result.Size(), 2, ());
        TEST(result.m_isComplete, ());
        TEST_EQUAL(result.m_status, RouterResultCode::NoError, ());
        TEST_EQUAL(result.m_distancesMeters[0][0], 0.0, ());
        TEST_GREATER(result.m_distancesMeters[0][1], 0.0, ());
    }

    UNIT_TEST(CalculateRoadDistanceMatrix_ReportsProgressForEachEntry) {
        std::vector<ms::LatLon> const stops = {
                ms::LatLon(52.5200, 13.4050),
                ms::LatLon(48.1351, 11.5820),
                ms::LatLon(53.5511, 9.9937)
        };
        RulerRouter router;
        std::vector<std::pair<size_t, size_t>> progressEvents;
        auto const result = CalculateRoadDistanceMatrix(
                router,
                stops,
                RouterDelegate(),
                [&progressEvents](size_t completed, size_t total) {
                    progressEvents.emplace_back(completed, total);
                });

        TEST_EQUAL(result.Size(), 3, ());
        TEST(result.m_isComplete, ());
        TEST_EQUAL(progressEvents.size(), 6, ());
        for (size_t idx = 0; idx < progressEvents.size(); ++idx) {
            TEST_EQUAL(progressEvents[idx].first, idx + 1, ());
            TEST_EQUAL(progressEvents[idx].second, 6, ());
        }
    }

    UNIT_TEST(CalculateRoadPath_RoundTripAndDuplicateConsecutiveStops) {
        ms::LatLon const berlin(52.5200, 13.4050);
        ms::LatLon const munich(48.1351, 11.5820);
        ms::LatLon const hamburg(53.5511, 9.9937);
        std::vector<ms::LatLon> const stops = {berlin, berlin, munich, hamburg, berlin};

        RulerRouter router;
        auto const result = CalculateRoadPath(router, stops);

        TEST(result.m_isComplete, ());
        TEST_EQUAL(result.m_status, RouterResultCode::NoError, ());
        TEST_EQUAL(result.m_legPolylines.size(), 4, ());
        TEST(result.m_legPolylines[0].empty(), ("Identical consecutive stops yield empty leg"));
        TEST_GREATER_OR_EQUAL(result.m_legPolylines[1].size(), 2, ());
        TEST_GREATER_OR_EQUAL(result.m_legPolylines[2].size(), 2, ());
        TEST_GREATER_OR_EQUAL(result.m_legPolylines[3].size(), 2, ());
        TEST_GREATER(result.m_totalDistanceMeters, 0.0, ());

        double const distanceOnly = CalculateRoadPathDistanceMeters(router, stops);
        TEST_ALMOST_EQUAL_ABS(distanceOnly, result.m_totalDistanceMeters, 1e-6, ());
    }

    UNIT_TEST(CalculateRoadPath_TooFewStops) {
        RulerRouter router;
        auto const emptyResult = CalculateRoadPath(router, {});
        TEST(emptyResult.m_isComplete, ());
        TEST_EQUAL(emptyResult.m_totalDistanceMeters, 0.0, ());
        TEST(emptyResult.m_legPolylines.empty(), ());

        auto const singleResult = CalculateRoadPath(router, {ms::LatLon(52.5200, 13.4050)});
        TEST(singleResult.m_isComplete, ());
        TEST_EQUAL(singleResult.m_totalDistanceMeters, 0.0, ());
        TEST(singleResult.m_legPolylines.empty(), ());
    }

    UNIT_TEST(CalculateRoadLegs_BatchWithAndWithoutPolylines) {
        ms::LatLon const berlin(52.5200, 13.4050);
        ms::LatLon const munich(48.1351, 11.5820);
        ms::LatLon const hamburg(53.5511, 9.9937);
        std::vector<RoadLegPair> const pairs = {
                {berlin, berlin},
                {berlin, munich},
                {munich, hamburg}
        };

        RulerRouter router;
        std::vector<std::pair<size_t, size_t>> progressEvents;
        auto const withPoly = CalculateRoadLegs(
                router,
                pairs,
                true,
                RouterDelegate(),
                [&progressEvents](size_t completed, size_t total) {
                    progressEvents.emplace_back(completed, total);
                });

        TEST(withPoly.m_isComplete, ());
        TEST_EQUAL(withPoly.Size(), 3, ());
        TEST_EQUAL(withPoly.m_distancesMeters[0], 0.0, ());
        TEST_EQUAL(withPoly.m_durationsSeconds[0], 0.0, ());
        TEST(withPoly.m_legPolylines[0].empty(), ());
        TEST_GREATER(withPoly.m_distancesMeters[1], 0.0, ());
        TEST_GREATER_OR_EQUAL(withPoly.m_legPolylines[1].size(), 2, ());
        TEST_GREATER(withPoly.m_distancesMeters[2], 0.0, ());
        TEST_GREATER_OR_EQUAL(withPoly.m_legPolylines[2].size(), 2, ());
        TEST_EQUAL(progressEvents.size(), 3, ());

        auto const withoutPoly = CalculateRoadLegs(router, pairs, false);
        TEST(withoutPoly.m_isComplete, ());
        TEST_EQUAL(withoutPoly.Size(), 3, ());
        TEST(withoutPoly.m_legPolylines.empty(), ());
        TEST_ALMOST_EQUAL_ABS(withoutPoly.m_distancesMeters[1], withPoly.m_distancesMeters[1], 1e-6, ());
    }

    UNIT_TEST(CalculateRoadLegs_RespectsCancellation) {
        ms::LatLon const berlin(52.5200, 13.4050);
        ms::LatLon const munich(48.1351, 11.5820);
        ms::LatLon const hamburg(53.5511, 9.9937);
        std::vector<RoadLegPair> const pairs = {
                {berlin, munich},
                {munich, hamburg},
                {hamburg, berlin}
        };

        RulerRouter router;
        size_t calls = 0;
        auto const result = CalculateRoadLegs(
                router,
                pairs,
                false,
                RouterDelegate(),
                {},
                [&calls]() { return calls++ >= 1; });

        TEST(!result.m_isComplete, ());
        TEST_EQUAL(result.m_status, RouterResultCode::Cancelled, ());
        TEST_EQUAL(result.Size(), 1, ());
    }
}  // namespace distance_matrix_test
