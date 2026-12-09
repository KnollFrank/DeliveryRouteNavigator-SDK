package app.organicmaps.sdk.routing;

import androidx.test.ext.junit.runners.AndroidJUnit4;

import org.junit.Assert;
import org.junit.BeforeClass;
import org.junit.Test;
import org.junit.runner.RunWith;

import app.organicmaps.sdk.Framework;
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
    }

    @Test
    public void testGeodesicDistanceMatrixEmpty() {
        final LatLon[] stops = new LatLon[0];
        final DistanceMatrixResult result = Framework.nativeCalculateGeodesicDistanceMatrix(stops, 100.0);

        Assert.assertNotNull(result);
        Assert.assertEquals(0, result.size());
        Assert.assertTrue(result.isComplete);
        Assert.assertEquals(0, result.distancesMeters.length);
        Assert.assertEquals(0, result.durationsSeconds.length);
    }

    @Test
    public void testGeodesicDistanceMatrixSinglePoint() {
        final LatLon[] stops = new LatLon[]{new LatLon(52.5200, 13.4050)}; // Berlin
        final DistanceMatrixResult result = Framework.nativeCalculateGeodesicDistanceMatrix(stops, 100.0);

        Assert.assertNotNull(result);
        Assert.assertEquals(1, result.size());
        Assert.assertTrue(result.isComplete);
        Assert.assertEquals(0.0, result.distancesMeters[0][0], 1e-6);
        Assert.assertEquals(0.0, result.durationsSeconds[0][0], 1e-6);
    }

    @Test
    public void testGeodesicDistanceMatrixMultiplePoints() {
        // Berlin, Munich, Hamburg
        final LatLon[] stops = new LatLon[]{
                new LatLon(52.5200, 13.4050), // 0: Berlin
                new LatLon(48.1351, 11.5820), // 1: Munich
                new LatLon(53.5511, 9.9937)   // 2: Hamburg
        };

        final double speedKmph = 100.0;
        final DistanceMatrixResult result = Framework.nativeCalculateGeodesicDistanceMatrix(stops, speedKmph);

        Assert.assertNotNull(result);
        Assert.assertEquals(3, result.size());
        Assert.assertTrue(result.isComplete);

        // Check diagonal elements (distance to self is 0)
        for (int i = 0; i < 3; ++i) {
            Assert.assertEquals(0.0, result.distancesMeters[i][i], 1e-6);
            Assert.assertEquals(0.0, result.durationsSeconds[i][i], 1e-6);
        }

        // Check symmetry and non-zero distances
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                Assert.assertEquals(result.distancesMeters[i][j], result.distancesMeters[j][i], 1e-6);
                Assert.assertEquals(result.durationsSeconds[i][j], result.durationsSeconds[j][i], 1e-6);

                if (i != j) {
                    Assert.assertTrue(result.distancesMeters[i][j] > 0.0);
                    Assert.assertTrue(result.durationsSeconds[i][j] > 0.0);
                }
            }
        }

        // Distance Berlin -> Munich is approximately 504 km (~504,000 meters)
        final double berlinMunichDist = result.distancesMeters[0][1];
        Assert.assertTrue(berlinMunichDist > 450000.0);
        Assert.assertTrue(berlinMunichDist < 550000.0);

        // Duration at 100 km/h: duration (seconds) = distance (meters) / (100 / 3.6)
        final double expectedDurationSec = berlinMunichDist / (100.0 / 3.6);
        Assert.assertEquals(expectedDurationSec, result.durationsSeconds[0][1], 1e-3);

        // Triangle inequality: d(0, 1) <= d(0, 2) + d(2, 1)
        Assert.assertTrue(result.distancesMeters[0][1] <= result.distancesMeters[0][2] + result.distancesMeters[2][1] + 1e-6);
    }

    @Test
    public void testCalculateRoadDistanceMatrix() {
        final LatLon[] stops = new LatLon[]{
                new LatLon(52.5200, 13.4050), // Berlin
                new LatLon(48.1351, 11.5820)  // Munich
        };
        final DistanceMatrixResult result = Framework.nativeCalculateRoadDistanceMatrix(stops);
        Assert.assertNotNull(result);
        Assert.assertEquals(2, result.size());
    }
}
