package app.organicmaps.sdk;

import androidx.annotation.Keep;
import androidx.annotation.UiThread;

/**
 * Listener notified on the UI thread when the user taps a custom pin displayed via
 * {@link Framework#setCustomPins(MapPin[])}.
 * Register through {@link Framework#setCustomPinClickListener(CustomPinClickListener)} and clear
 * with {@code null} when its host ends.
 */
public interface CustomPinClickListener
{
  /**
   * Called on the UI thread when a custom pin is tapped.
   *
   * @param pinIndex Zero-based index of the tapped pin in the array passed to
   *                 {@link Framework#setCustomPins(MapPin[])}.
   */
  @Keep
  @UiThread
  void onCustomPinClicked(int pinIndex);
}
