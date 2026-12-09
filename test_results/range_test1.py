from matplotlib import pyplot as plt
import pandas as pd

"""
 With this test, I walked the transmitting node out of my room, 
 up the stairs into a closet, stood there for a few moments, and then
 walked back down. 

TODO: study this more
SF: 7 (short airtime, quick feedback)
BW: 125 khz
CR: 4/5 (good starting point)
LDRO: off for now
 """

df = pd.read_csv("/Users/zacharyhaslam/embedded/esp/mesh_lab/test_results/rssi_test3_sf9.csv")
df["Elapsed"] = df["Elapsed"] - 1; 

seconds_elapsed = df["Elapsed"]
rssi = df["RssiPkt"]
snr = df["SnrPkt"]
signal_rssi = df["SignalRssiPkt"]

plt.title("Signal range test #3 - down the street and back SF 9")
plt.xlabel("Seconds elapsed")
plt.plot(seconds_elapsed, rssi, label="RssiPkt", linestyle="-", marker="o")
plt.plot(seconds_elapsed, snr, label="SnrPkt", linestyle="-", marker="o")
plt.plot(seconds_elapsed, signal_rssi, label="SignalRssi", linestyle="-", marker="o")
plt.legend()
plt.show()