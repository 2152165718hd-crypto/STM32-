"""Verify rapid reporting and keep 2s production headroom below OneNET's 1/s uplink limit."""
import argparse
from datetime import datetime
import json
from pathlib import Path
from verify_board_cloud import Board, Cloud, monitor, require, stamp, write_json

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--seconds', type=int, default=180)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    require(60 <= args.seconds <= 3600, 'Each candidate must be observed for 60..3600 seconds')
    folder = args.output or ROOT / 'Output/Validation' / ('realtime-' + datetime.now().strftime('%Y%m%d-%H%M%S'))
    folder.mkdir(parents=True, exist_ok=True)
    board = None
    result = {'started_at': stamp(), 'status': 'running', 'candidates': [], 'selected_interval': None,
              'selection_policy': '2s reporting leaves capacity for command replies below the official 1/s device uplink limit'}
    original = None
    selected = None
    try:
        board = Board(folder)
        cloud = Cloud(folder)
        original = board.ready()['config']['interval']
        result['original_interval'] = original
        cloud.model()
        for interval in (2, 1):
            candidate_folder = folder / (str(interval) + 's')
            candidate_folder.mkdir(exist_ok=True)
            candidate = {'interval': interval, 'functional_status': 'passed'}
            def save():
                write_json(candidate_folder / 'cloud-board-tests.json', candidate)
            try:
                response = cloud.set_interval(interval)
                require(response.get('code') == 0 and response.get('data', {}).get('code') == 200,
                        'The device did not acknowledge the requested report interval')
                board.ready(interval)
                board.report()
                cloud.properties(interval)
                monitor(board, cloud, candidate, args.seconds, candidate_folder, save)
                candidate['status'] = 'passed'
                if interval == 2:
                    selected = interval
            except Exception as error:
                candidate['status'] = 'failed'
                candidate['failure'] = str(error) if isinstance(error, RuntimeError) else type(error).__name__
            save()
            result['candidates'].append(candidate)
            write_json(folder / 'selection.json', result)
        require(selected is not None, 'Neither candidate passed; restore the original period')
        response = cloud.set_interval(selected)
        require(response.get('code') == 0 and response.get('data', {}).get('code') == 200,
                'Final report interval could not be saved')
        final = board.ready(selected)
        result['selected_interval'] = selected
        result['saved_sequence'] = final['config']['sequence']
        result['status'] = 'passed'
    except Exception as error:
        result['status'] = 'failed'
        result['failure'] = str(error) if isinstance(error, RuntimeError) else type(error).__name__
        if board and original is not None:
            try:
                fallback = selected if selected is not None else original
                board.command('period ' + str(fallback), 1)
                result['fallback_interval'] = board.status()['config']['interval']
            except Exception:
                result['fallback_failed'] = True
    finally:
        if board:
            board.close()
        result['finished_at'] = stamp()
        write_json(folder / 'selection.json', result)
    print(json.dumps({'status': result['status'], 'selected_interval': result['selected_interval'],
                      'output': str(folder)}, ensure_ascii=True), flush=True)
    if result['status'] != 'passed':
        raise SystemExit(1)


if __name__ == '__main__':
    main()
