package app.organicmaps.sdk.location;

import androidx.annotation.NonNull;

/**
 * Record representing WGS84 point coordinates (latitude and longitude).
 * Corresponds to ms::LatLon in core C++ library.
 */
public record LatLon(double lat, double lon)
{
  public static final double MIN_LAT = -90.0;
  public static final double MAX_LAT = 90.0;
  public static final double MIN_LON = -180.0;
  public static final double MAX_LON = 180.0;
  public static final double INVALID = -1000.0;

  @NonNull
  public static LatLon invalid()
  {
    return new LatLon(INVALID, INVALID);
  }

  @NonNull
  public static LatLon zero()
  {
    return new LatLon(0.0, 0.0);
  }

  public boolean isValid()
  {
    return lat != INVALID && lon != INVALID;
  }

  public double getLat()
  {
    return lat;
  }

  public double getLon()
  {
    return lon;
  }
}
