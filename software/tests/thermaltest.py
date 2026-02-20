from pylepton import Lepton
import cv2
import numpy as np

# Open the Lepton camera over SPI
with Lepton("/dev/spidev1.0") as lep:
    while True:
        # Capture one thermal frame (16-bit values)
        frame, _ = lep.capture()

        # Limit values to valid range
        frame = np.clip(frame, 0, 65535)

        # Scale 16-bit thermal data down to 8-bit for display
        frame = cv2.normalize(frame, None, 0, 255, cv2.NORM_MINMAX)
        frame = frame.astype(np.uint8)

        # Show the frame in a window
        cv2.imshow("Lepton Thermal", frame)

        # Exit when ESC key is pressed
        if cv2.waitKey(1) & 0xFF == 27:
            break

# Clean up windows
cv2.destroyAllWindows()