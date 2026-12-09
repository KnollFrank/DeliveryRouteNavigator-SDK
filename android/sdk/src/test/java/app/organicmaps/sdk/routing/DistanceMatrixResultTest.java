package app.organicmaps.sdk.routing;

import org.junit.Assert;
import org.junit.Test;

public class DistanceMatrixResultTest {

    @Test
    public void testDistanceMatrixResultSizeAndCompletion() {
        double[][] distances =
                new double[][]{
                        {0.0, 500.0},
                        {500.0, 0.0}
                };
        double[][] durations =
                new double[][]{
                        {0.0, 36.0},
                        {36.0, 0.0}
                };

        final DistanceMatrixResult result = new DistanceMatrixResult(distances, durations, true);
        Assert.assertEquals(2, result.size());
        Assert.assertTrue(result.isComplete);
        Assert.assertEquals(500.0, result.distancesMeters[0][1], 1e-6);
        Assert.assertEquals(36.0, result.durationsSeconds[0][1], 1e-6);

        DistanceMatrixResult incompleteResult = new DistanceMatrixResult(distances, durations, false);
        Assert.assertFalse(incompleteResult.isComplete);
    }
}
