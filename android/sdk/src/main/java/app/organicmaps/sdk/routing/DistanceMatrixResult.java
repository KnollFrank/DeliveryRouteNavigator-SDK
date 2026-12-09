package app.organicmaps.sdk.routing;

import androidx.annotation.NonNull;

/**
 * Result of a distance matrix calculation for route stops.
 * Contains 2D arrays of pairwise distances (meters) and estimated durations (seconds).
 * The {@link #isComplete} flag indicates whether all pairs were successfully routed on the road network.
 */
public final class DistanceMatrixResult {

    @NonNull
    public final double[][] distancesMeters;
    @NonNull
    public final double[][] durationsSeconds;

    /**
     * {@code true} if all stop-to-stop pairs were successfully calculated using the road network (.mwm map files).
     * {@code false} if calculation failed for any pair (e.g. missing map coverage or unrouteable stops).
     */
    public final boolean isComplete;

    public DistanceMatrixResult(@NonNull double[][] distancesMeters, @NonNull double[][] durationsSeconds, boolean isComplete) {
        this.distancesMeters = distancesMeters;
        this.durationsSeconds = durationsSeconds;
        this.isComplete = isComplete;
    }

    /**
     * Returns the number of stops in the distance matrix.
     */
    public int size() {
        return distancesMeters.length;
    }
}
