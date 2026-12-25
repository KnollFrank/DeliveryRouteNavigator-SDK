package app.organicmaps.sdk.routing;

import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;

import org.junit.Assert;
import org.junit.BeforeClass;
import org.junit.Test;
import org.junit.runner.RunWith;

import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.location.LatLon;

/**
 * Instrumented test for distance matrix calculations via JNI.
 * Mirrors libs/routing/routing_tests/distance_matrix_test.cpp.
 */
@RunWith(AndroidJUnit4.class)
public class DistanceMatrixTest {

    @BeforeClass
    public static void setUpClass() {
        System.loadLibrary("organicmaps");
        final var instrumentation = InstrumentationRegistry.getInstrumentation();
        instrumentation.runOnMainSync(() -> {
            try {
                final OrganicMaps sdk = new OrganicMaps(instrumentation.getTargetContext(), "test", "app.organicmaps.sdk.test", 1, "test");
                sdk.init();
            } catch (Exception e) {
                throw new RuntimeException(e);
            }
        });
    }

    @Test
    public void testGeodesicDistanceMatrixEmpty() {
        final LatLon[] stops = new LatLon[0];
        final DistanceMatrixResult result = Framework.calculateGeodesicDistanceMatrix(stops, 100.0);

        Assert.assertNotNull(result);
        Assert.assertEquals(0, result.size());
        Assert.assertTrue(result.isComplete);
        Assert.assertEquals(0, result.distancesMeters.length);
        Assert.assertEquals(0, result.durationsSeconds.length);
    }

    @Test
    public void testGeodesicDistanceMatrixSinglePoint() {
        final LatLon[] stops = new LatLon[]{new LatLon(48.4754, 8.9341)}; // Rottenburg am Neckar
        final DistanceMatrixResult result = Framework.calculateGeodesicDistanceMatrix(stops, 100.0);

        Assert.assertNotNull(result);
        Assert.assertEquals(1, result.size());
        Assert.assertTrue(result.isComplete);
        Assert.assertEquals(0.0, result.distancesMeters[0][0], 1e-6);
        Assert.assertEquals(0.0, result.durationsSeconds[0][0], 1e-6);
    }

    @Test
    public void testGeodesicDistanceMatrixMultiplePoints() {
        // Rottenburg am Neckar, Hirschau, Tübingen
        final LatLon[] stops =
                new LatLon[]{
                        new LatLon(48.4754, 8.9341), // 0: Rottenburg am Neckar
                        new LatLon(48.5303, 9.0061), // 1: Hirschau
                        new LatLon(48.5216, 9.0576)  // 2: Tübingen
                };

        final double speedKmph = 50.0;
        final DistanceMatrixResult result = Framework.calculateGeodesicDistanceMatrix(stops, speedKmph);

        Assert.assertNotNull(result);
        Assert.assertEquals(3, result.size());
        Assert.assertTrue(result.isComplete);

        // Check diagonal elements (distance to self is 0)
        for (int idx = 0; idx < 3; ++idx) {
            Assert.assertEquals(0.0, result.distancesMeters[idx][idx], 1e-6);
            Assert.assertEquals(0.0, result.durationsSeconds[idx][idx], 1e-6);
        }

        // Check symmetry and non-zero distances
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                Assert.assertEquals(result.distancesMeters[r][c], result.distancesMeters[c][r], 1e-6);
                Assert.assertEquals(result.durationsSeconds[r][c], result.durationsSeconds[c][r], 1e-6);

                if (r != c) {
                    Assert.assertTrue(result.distancesMeters[r][c] > 0.0);
                    Assert.assertTrue(result.durationsSeconds[r][c] > 0.0);
                }
            }
        }
    }

    @Test
    public void testCalculateRoadDistanceMatrix() {
        // Rottenburg am Neckar and Hirschau (Tübingen region mwm map data)
        final LatLon[] stops =
                new LatLon[]{
                        new LatLon(48.4754, 8.9341), // Rottenburg am Neckar
                        new LatLon(48.5303, 9.0061)  // Hirschau
                };
        final DistanceMatrixResult result = Framework.calculateRoadDistanceMatrix(stops);
        Assert.assertNotNull(result);
        Assert.assertEquals(2, result.size());
    }

    @Test
    public void testCalculateRoadDistanceMatrixWithProgressListener() {
        final LatLon[] stops =
                new LatLon[]{
                        new LatLon(48.4754, 8.9341), // Rottenburg am Neckar
                        new LatLon(48.5303, 9.0061)  // Hirschau
                };
        final DistanceMatrixResult result =
                Framework.calculateRoadDistanceMatrix(stops, (completedEntries, totalEntries) -> {
                    Assert.assertTrue(completedEntries > 0);
                    Assert.assertEquals(2, totalEntries);
                });
        Assert.assertNotNull(result);
        Assert.assertEquals(2, result.size());
    }
}
