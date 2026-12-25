package app.organicmaps.sdk.routing;

import androidx.annotation.Keep;

/**
 * Listener notified asynchronously as individual off-diagonal entries of a road distance matrix are calculated.
 */
@Keep
@FunctionalInterface
public interface DistanceMatrixProgressListener
{
  /**
   * Called after a road distance matrix entry has been calculated.
   * Dispatched asynchronously on a background thread so listener execution does not block
   * the calculation of subsequent matrix entries.
   *
   * @param completedEntries Number of off-diagonal matrix entries calculated so far (from 1 to {@code totalEntries}).
   * @param totalEntries     Total number of off-diagonal matrix entries to calculate ({@code n * (n - 1)}).
   */
  @Keep
  void onProgress(int completedEntries, int totalEntries);
}
