#include "routing/distance_matrix.hpp"
#include "routing/route.hpp"

#include "geometry/mercator.hpp"

#include "base/assert.hpp"

namespace routing {
    DistanceMatrixResult CalculateRoadDistanceMatrix(IRouter &router,
                                                     std::vector<ms::LatLon> const &stops,
                                                     RouterDelegate const &delegate,
                                                     DistanceMatrixProgressCallback const &progressCallback) {
        DistanceMatrixResult result;
        size_t const n = stops.size();
        result.m_distancesMeters.assign(n, std::vector<double>(n, 0.0));
        result.m_durationsSeconds.assign(n, std::vector<double>(n, 0.0));

        if (n == 0) {
            result.m_isComplete = true;
            result.m_status = RouterResultCode::NoError;
            return result;
        }

        size_t const totalEntries = n > 1 ? n * (n - 1) : 0;
        size_t completedEntries = 0;

        for (size_t i = 0; i < n; ++i) {
            for (size_t j = 0; j < n; ++j) {
                if (i == j)
                    continue;

                if (delegate.IsCancelled()) {
                    result.m_isComplete = false;
                    result.m_status = RouterResultCode::Cancelled;
                    return result;
                }

                m2::PointD const from = mercator::FromLatLon(stops[i]);
                m2::PointD const to = mercator::FromLatLon(stops[j]);
                if (from.EqualDxDy(to, mercator::kPointEqualityEps)) {
                    result.m_distancesMeters[i][j] = 0.0;
                    result.m_durationsSeconds[i][j] = 0.0;
                    ++completedEntries;
                    if (progressCallback)
                        progressCallback(completedEntries, totalEntries);
                    continue;
                }

                Checkpoints const checkpoints(from, to);
                RoutesResult routesResult(router.GetName(), 0);

                RouterResultCode const code = router.CalculateRoute(
                        checkpoints, m2::PointD::Zero() /* startDirection */, false /* adjust */,
                        false /* needAlternatives */, delegate, routesResult);

                if ((code == RouterResultCode::NoError || code == RouterResultCode::HasWarnings) &&
                    routesResult.IsValid()) {
                    Route const activeRoute(routesResult.GetActive());
                    result.m_distancesMeters[i][j] = activeRoute.GetTotalDistanceMeters();
                    result.m_durationsSeconds[i][j] = activeRoute.GetTotalTimeSec();
                    ++completedEntries;
                    if (progressCallback)
                        progressCallback(completedEntries, totalEntries);
                } else {
                    // Pair routing failed. Do not fallback to geodesic automatically.
                    result.m_isComplete = false;
                    result.m_status = (code != RouterResultCode::NoError) ? code
                                                                          : RouterResultCode::RouteNotFound;
                    return result;
                }
            }
        }

        result.m_isComplete = true;
        result.m_status = RouterResultCode::NoError;
        return result;
    }

    RoadPathResult CalculateRoadPath(IRouter & router,
                                     std::vector<ms::LatLon> const & stops,
                                     RouterDelegate const & delegate) {
        RoadPathResult result;
        if (stops.size() < 2) {
            result.m_isComplete = true;
            result.m_status = RouterResultCode::NoError;
            return result;
        }

        result.m_legPolylines.reserve(stops.size() - 1);
        for (size_t i = 0; i + 1 < stops.size(); ++i) {
            if (delegate.IsCancelled()) {
                result.m_isComplete = false;
                result.m_status = RouterResultCode::Cancelled;
                return result;
            }

            m2::PointD const from = mercator::FromLatLon(stops[i]);
            m2::PointD const to = mercator::FromLatLon(stops[i + 1]);
            if (from.EqualDxDy(to, mercator::kPointEqualityEps)) {
                result.m_legPolylines.emplace_back();
                continue;
            }

            Checkpoints const checkpoints(from, to);
            RoutesResult routesResult(router.GetName(), 0);
            RouterResultCode const code = router.CalculateRoute(
                    checkpoints, m2::PointD::Zero() /* startDirection */, false /* adjust */,
                    false /* needAlternatives */, delegate, routesResult);

            if ((code == RouterResultCode::NoError || code == RouterResultCode::HasWarnings) &&
                routesResult.IsValid()) {
                Route const activeRoute(routesResult.GetActive());
                result.m_totalDistanceMeters += activeRoute.GetTotalDistanceMeters();
                auto const & polyPoints = activeRoute.GetPoly().GetPoints();
                std::vector<ms::LatLon> legPoints;
                legPoints.reserve(polyPoints.size());
                for (auto const & pt : polyPoints)
                    legPoints.push_back(mercator::ToLatLon(pt));
                result.m_legPolylines.push_back(std::move(legPoints));
            } else {
                result.m_isComplete = false;
                result.m_status = (code != RouterResultCode::NoError) ? code : RouterResultCode::RouteNotFound;
                return result;
            }
        }
        result.m_isComplete = true;
        result.m_status = RouterResultCode::NoError;
        return result;
    }

    double CalculateRoadPathDistanceMeters(IRouter & router,
                                           std::vector<ms::LatLon> const & stops,
                                           RouterDelegate const & delegate) {
        auto const result = CalculateRoadPath(router, stops, delegate);
        return result.m_isComplete ? result.m_totalDistanceMeters : -1.0;
    }

    RoadLegsResult CalculateRoadLegs(IRouter & router,
                                     std::vector<RoadLegPair> const & pairs,
                                     bool includePolylines,
                                     RouterDelegate const & delegate,
                                     DistanceMatrixProgressCallback const & progressCallback,
                                     std::function<bool()> const & isCancelled) {
        RoadLegsResult result;
        size_t const totalLegs = pairs.size();
        if (totalLegs == 0) {
            result.m_isComplete = true;
            result.m_status = RouterResultCode::NoError;
            return result;
        }

        result.m_distancesMeters.reserve(totalLegs);
        result.m_durationsSeconds.reserve(totalLegs);
        if (includePolylines)
            result.m_legPolylines.reserve(totalLegs);

        size_t completedLegs = 0;
        for (auto const & pair : pairs) {
            if (delegate.IsCancelled() || (isCancelled && isCancelled())) {
                result.m_isComplete = false;
                result.m_status = RouterResultCode::Cancelled;
                return result;
            }

            m2::PointD const from = mercator::FromLatLon(pair.m_from);
            m2::PointD const to = mercator::FromLatLon(pair.m_to);
            if (from.EqualDxDy(to, mercator::kPointEqualityEps)) {
                result.m_distancesMeters.push_back(0.0);
                result.m_durationsSeconds.push_back(0.0);
                if (includePolylines)
                    result.m_legPolylines.emplace_back();
                ++completedLegs;
                if (progressCallback)
                    progressCallback(completedLegs, totalLegs);
                continue;
            }

            Checkpoints const checkpoints(from, to);
            RoutesResult routesResult(router.GetName(), 0);
            RouterResultCode const code = router.CalculateRoute(
                    checkpoints, m2::PointD::Zero() /* startDirection */, false /* adjust */,
                    false /* needAlternatives */, delegate, routesResult);

            if ((code == RouterResultCode::NoError || code == RouterResultCode::HasWarnings) &&
                routesResult.IsValid()) {
                Route const activeRoute(routesResult.GetActive());
                result.m_distancesMeters.push_back(activeRoute.GetTotalDistanceMeters());
                result.m_durationsSeconds.push_back(activeRoute.GetTotalTimeSec());
                if (includePolylines) {
                    auto const & polyPoints = activeRoute.GetPoly().GetPoints();
                    std::vector<ms::LatLon> legPoints;
                    legPoints.reserve(polyPoints.size());
                    for (auto const & pt : polyPoints)
                        legPoints.push_back(mercator::ToLatLon(pt));
                    result.m_legPolylines.push_back(std::move(legPoints));
                }
                ++completedLegs;
                if (progressCallback)
                    progressCallback(completedLegs, totalLegs);
            } else {
                result.m_isComplete = false;
                result.m_status = (code != RouterResultCode::NoError) ? code : RouterResultCode::RouteNotFound;
                return result;
            }
        }

        result.m_isComplete = true;
        result.m_status = RouterResultCode::NoError;
        return result;
    }

    DistanceMatrixResult
    CalculateGeodesicDistanceMatrix(std::vector<ms::LatLon> const &stops, double speedKmph) {
        DistanceMatrixResult result;
        size_t const n = stops.size();
        result.m_distancesMeters.assign(n, std::vector<double>(n, 0.0));
        result.m_durationsSeconds.assign(n, std::vector<double>(n, 0.0));
        result.m_isComplete = true;
        result.m_status = RouterResultCode::NoError;

        double const speedMps = speedKmph > 0.0 ? (speedKmph / 3.6) : 0.0;

        for (size_t i = 0; i < n; ++i) {
            for (size_t j = i + 1; j < n; ++j) {
                double const distM = ms::DistanceOnEarth(stops[i], stops[j]);
                double const durS = speedMps > 0.0 ? (distM / speedMps) : 0.0;

                result.m_distancesMeters[i][j] = distM;
                result.m_distancesMeters[j][i] = distM;

                result.m_durationsSeconds[i][j] = durS;
                result.m_durationsSeconds[j][i] = durS;
            }
        }

        return result;
    }

    DistanceMatrixResult
    CalculateGeodesicDistanceMatrix(std::vector<m2::PointD> const &stops, double speedKmph) {
        std::vector<ms::LatLon> latLons;
        latLons.reserve(stops.size());
        for (auto const &pt: stops)
            latLons.push_back(mercator::ToLatLon(pt));

        return CalculateGeodesicDistanceMatrix(latLons, speedKmph);
    }

    DistanceMatrixResult CalculateDistanceMatrix(std::vector<ms::LatLon> const &stops,
                                                 PairDistanceCalculator const &calcFn) {
        ASSERT(calcFn, ("Distance calculator function must be valid"));

        DistanceMatrixResult result;
        size_t const n = stops.size();
        result.m_distancesMeters.assign(n, std::vector<double>(n, 0.0));
        result.m_durationsSeconds.assign(n, std::vector<double>(n, 0.0));
        result.m_isComplete = true;
        result.m_status = RouterResultCode::NoError;

        for (size_t i = 0; i < n; ++i) {
            for (size_t j = 0; j < n; ++j) {
                if (i == j)
                    continue;

                auto const [distM, durS] = calcFn(stops[i], stops[j]);
                result.m_distancesMeters[i][j] = distM;
                result.m_durationsSeconds[i][j] = durS;
            }
        }

        return result;
    }
}  // namespace routing
