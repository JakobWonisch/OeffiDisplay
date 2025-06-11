import requests

def get_realtime(stop_ids):
    data = { "stopId": stop_ids }
    response = requests.get('https://www.wienerlinien.at/ogd_realtime/monitor?', data=data)
    print(response.status_code)

    result = response.json()
    print(result)