#pragma once

#include "routing/router.hpp"
#include "routing/router_delegate.hpp"

#include "geometry/distance_on_sphere.hpp"
#include "geometry/point2d.hpp"

#include <functional>
#include <utility>
#include <vector>

namespace routing
{
/// \brief Result structure containing pairwise distance and duration matrices between stops.
struct DistanceMatrixResult
{
  /// 2D matrix of distances in meters.
  /// m_distancesMeters[i][j] is the distance from stop i to stop j.
  std::vector<std::vector<double>> m_distancesMeters;

  /// 2D matrix of estimated travel times in seconds.
  /// m_durationsSeconds[i][j] is the travel time from stop i to stop j.
  std::vector<std::vector<double>> m_durationsSeconds;

  /// Status code indicating whether all pair routes were successfully calculated via road graph.
  RouterResultCode m_status = RouterResultCode::NoError;

  /// Flag indicating whether the matrix calculation succeeded for all pairs using road routing.
  bool m_isComplete = false;

  [[nodiscard]] size_t Size() const { return m_distancesMeters.size(); }
};

/// \brief Callback invoked after each off-diagonal road distance matrix entry (i != j) is calculated.
/// \param completedEntries Number of matrix entries calculated so far (1..totalEntries).
/// \param totalEntries Total number of off-diagonal matrix entries to calculate (n * (n - 1)).
using DistanceMatrixProgressCallback = std::function<void(size_t completedEntries, size_t totalEntries)>;

/// \brief Computes a road network distance matrix for a list of LatLon coordinates using an IRouter (e.g. IndexRouter with .mwm map files).
/// For each pair (i, j) with i != j, calculates the actual route using mwm road data, turn restrictions, speed limits, and one-ways.
/// NO automatic fallback to geodesic distance is performed. If any pair fails to route (e.g. missing mwm map data),
/// m_isComplete is set to false and m_status contains the error code.
/// \param router The routing engine instance (e.g. IndexRouter configured with .mwm data).
/// \param stops Vector of latitude/longitude stop coordinates.
/// \param delegate Delegate for cancellation and progress reporting.
/// \param progressCallback Optional callback invoked after each calculated matrix entry.
/// \returns DistanceMatrixResult containing NxN distance (meters) and duration (seconds) matrices.
DistanceMatrixResult CalculateRoadDistanceMatrix(IRouter & router,
                                                 std::vector<ms::LatLon> const & stops,
                                                 RouterDelegate const & delegate = RouterDelegate(),
                                                 DistanceMatrixProgressCallback const & progressCallback = {});

/// \brief Computes a geodesic (great-circle Earth) distance matrix for a list of LatLon coordinates.
/// Can be explicitly called if CalculateRoadDistanceMatrix fails or map data is missing.
/// \param stops Vector of latitude/longitude stop coordinates.
/// \param speedKmph Average speed in km/h used to calculate travel duration (default: 50.0 km/h).
/// \returns DistanceMatrixResult containing NxN distance (meters) and duration (seconds) matrices with m_isComplete = true.
DistanceMatrixResult CalculateGeodesicDistanceMatrix(std::vector<ms::LatLon> const & stops,
                                                    double speedKmph = 50.0);

/// \brief Computes a geodesic distance matrix for a list of Mercator points (m2::PointD).
/// \param stops Vector of Mercator point stop coordinates.
/// \param speedKmph Average speed in km/h used to calculate travel duration (default: 50.0 km/h).
/// \returns DistanceMatrixResult containing NxN distance (meters) and duration (seconds) matrices with m_isComplete = true.
DistanceMatrixResult CalculateGeodesicDistanceMatrix(std::vector<m2::PointD> const & stops,
                                                    double speedKmph = 50.0);

/// \brief Custom distance calculator function type.
/// Accepts (from, to) coordinates and returns std::pair<distanceMeters, durationSeconds>.
using PairDistanceCalculator = std::function<std::pair<double, double>(ms::LatLon const & from, ms::LatLon const & to)>;

/// \brief Result structure containing total road distance and per-leg road polylines along an ordered stop sequence.
struct RoadPathResult
{
  /// Total road distance in meters summed across all consecutive legs.
  double m_totalDistanceMeters = 0.0;

  /// One WGS84 polyline per consecutive leg (stops[i] -> stops[i + 1]).
  /// Equal consecutive stops produce an empty leg polyline.
  std::vector<std::vector<ms::LatLon>> m_legPolylines;

  /// Status code indicating whether all legs were successfully calculated via road graph.
  RouterResultCode m_status = RouterResultCode::NoError;

  /// Flag indicating whether all legs succeeded using road routing.
  bool m_isComplete = false;
};

/// \brief Computes total road network distance and per-leg road polylines along an ordered sequence of stops
/// (summing consecutive legs stops[i] -> stops[i + 1]).
/// Equal consecutive stops contribute 0 meters and an empty leg polyline.
/// If any leg fails to route, m_isComplete is set to false and m_status contains the error code.
RoadPathResult CalculateRoadPath(IRouter & router,
                                 std::vector<ms::LatLon> const & stops,
                                 RouterDelegate const & delegate = RouterDelegate());

/// \brief Computes total road network distance in meters along an ordered sequence of stops
/// (summing consecutive legs stops[i] -> stops[i + 1]).
/// Equal consecutive stops contribute 0 meters. Returns a negative value if any leg fails to route.
double CalculateRoadPathDistanceMeters(IRouter & router,
                                       std::vector<ms::LatLon> const & stops,
                                       RouterDelegate const & delegate = RouterDelegate());

/// \brief Directed stop pair (from -> to) for batch road leg calculation.
struct RoadLegPair
{
  ms::LatLon m_from;
  ms::LatLon m_to;
};

/// \brief Result structure containing per-pair road distances, durations, and optional polylines.
struct RoadLegsResult
{
  /// Road distances in meters for each calculated pair in input order.
  std::vector<double> m_distancesMeters;

  /// Estimated travel times in seconds for each calculated pair in input order.
  std::vector<double> m_durationsSeconds;

  /// Optional WGS84 polylines for each calculated pair (populated only when requested).
  /// Equal endpoints produce an empty leg polyline.
  std::vector<std::vector<ms::LatLon>> m_legPolylines;

  /// Status code indicating whether all requested pairs were successfully calculated via road graph.
  RouterResultCode m_status = RouterResultCode::NoError;

  /// Flag indicating whether all requested pairs succeeded using road routing.
  bool m_isComplete = false;

  [[nodiscard]] size_t Size() const { return m_distancesMeters.size(); }
};

/// \brief Computes road distances, durations, and optional polylines for an arbitrary batch of
/// directed stop pairs using a single IRouter instance.
/// Equal endpoints contribute 0 meters, 0 seconds, and (when requested) an empty leg polyline.
/// Stops early and preserves already calculated legs when any pair fails or cancellation is requested.
RoadLegsResult CalculateRoadLegs(IRouter & router,
                                 std::vector<RoadLegPair> const & pairs,
                                 bool includePolylines,
                                 RouterDelegate const & delegate = RouterDelegate(),
                                 DistanceMatrixProgressCallback const & progressCallback = {},
                                 std::function<bool()> const & isCancelled = {});

/// \brief Computes a distance matrix for a list of LatLon stops using a custom pairwise calculator.
/// \param stops Vector of latitude/longitude stop coordinates.
/// \param calcFn Custom function taking (from, to) and returning (distanceMeters, durationSeconds).
/// \returns DistanceMatrixResult containing NxN distance (meters) and duration (seconds) matrices.
DistanceMatrixResult CalculateDistanceMatrix(std::vector<ms::LatLon> const & stops,
                                            PairDistanceCalculator const & calcFn);
}  // namespace routing
