from threading import Thread
from time import sleep, time

import requests
from flask import Flask, jsonify, request
from google.protobuf.message import DecodeError
from google.transit import gtfs_realtime_pb2 as gtfs

STATION = "116 St-Columbia Univ"
LINE = "1"
DIRECTIONS = {
    "downtown": ("Downtown", "117S"),
    "uptown": ("Uptown", "117N"),
}
FEED_URL = "https://api-endpoint.mta.info/Dataservice/mtagtfsfeeds/nyct%2Fgtfs"
PORT = 5001
REFRESH_SECONDS = 30
MAX_FEED_AGE_SECONDS = 120

app = Flask(__name__)
cached_feed = None


def extract_arrivals(feed, now, stop_id):
    predictions = {}
    for entity in feed.entity:
        if entity.is_deleted or not entity.HasField("trip_update"):
            continue
        update = entity.trip_update
        trip = update.trip
        if trip.route_id != LINE or trip.schedule_relationship in (
            gtfs.TripDescriptor.CANCELED, gtfs.TripDescriptor.DELETED
        ):
            continue
        for stop in update.stop_time_update:
            if stop.stop_id != stop_id or stop.schedule_relationship in (
                gtfs.TripUpdate.StopTimeUpdate.SKIPPED,
                gtfs.TripUpdate.StopTimeUpdate.NO_DATA,
            ):
                continue
            arrival = stop.arrival.time or stop.departure.time
            if arrival <= now:
                continue
            key = (trip.start_date, trip.trip_id)
            previous = predictions.get(key)
            if previous is None or arrival < previous["arrival_time"]:
                predictions[key] = {"arrival_time": arrival}
    return sorted(predictions.values(), key=lambda item: item["arrival_time"])


def refresh_feed():
    global cached_feed
    try:
        response = requests.get(FEED_URL, timeout=(3, 5))
        response.raise_for_status()
        feed = gtfs.FeedMessage()
        feed.ParseFromString(response.content)
        if not feed.IsInitialized() or not feed.header.timestamp:
            raise ValueError("Missing MTA feed header or timestamp")
        now = int(time())
        predictions = {
            key: extract_arrivals(feed, now, stop_id)
            for key, (_, stop_id) in DIRECTIONS.items()
        }
        snapshot = (feed.header.timestamp, predictions)
        cached_feed = snapshot
    except (requests.RequestException, DecodeError, ValueError) as error:
        app.logger.warning("MTA update failed: %s", error)


def update_loop():
    while True:
        refresh_feed()
        sleep(REFRESH_SECONDS)


@app.get("/arrivals")
def arrivals():
    direction = request.args.get("direction", "downtown").lower()
    if direction not in DIRECTIONS:
        return jsonify(status="error", message="Choose downtown or uptown"), 400
    now = int(time())
    snapshot = cached_feed
    timestamp, by_direction = snapshot if snapshot is not None else (0, {})
    predictions = by_direction.get(direction, [])
    fresh = snapshot is not None and -60 <= now - timestamp <= MAX_FEED_AGE_SECONDS
    return jsonify(
        station=STATION,
        line=LINE,
        direction=DIRECTIONS[direction][0],
        status="ok" if fresh else "unavailable",
        server_time=now,
        arrivals=[item for item in predictions if item["arrival_time"] > now][:5]
        if fresh else [],
    ), 200 if fresh else 503


if __name__ == "__main__":
    Thread(target=update_loop, daemon=True).start()
    app.run(host="0.0.0.0", port=PORT)
