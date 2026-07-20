
import binascii
import json
import serial
import serial.tools.list_ports
import time

from enum import Enum
from typing import Any, Tuple, Optional

ARDUINO_MEGA_VID_PID: str = '2341:0042'             # NOTE: DO NOT DELETE: Vendor/Product ID for identifying Arduino Board
ARDUINO_SERIAL_NUMBER: str = '3433132393535110B1B0' # NOTE: CHANGE TO MATCH S/N of Arduino Board being used: Arduino Serial Number to lookup which serial port it is occupying 

"""
NOTE:
Following components are needed
    - 24v power supply (possibly 12v since motors are 12v input, need to validate)
    - Arduino Board
    - Molex cable

Molex Cable has 8 wires (Red, Black, Green, White, Blue, Orange, Yellow, Gray), and it can allow to control up to 4 motors 

Connect Molex Cable into either PLUG 1, PLUG 3, PLUG 5 on the arduino board (These plugs allow for controlling up to 4 motors)

Motor Mapping based on PLUGS
    - PLUG 1: 0, 1, 2, 3
    - PLUG 3: 4, 5, 6, 7
    - PLUG 5: 8, 9, 10, 11

The following are the wire pairs for each motor (Assuming we are using PLUG 1)
Red/Black: Motor 0
Green/White: Motor 1
Blue/Orange: Motor 2
Gray/Yellow: Motor 3

In terms code: Only focus on where if __name__ == main, since that is where you can add code to move motor(s) forward/backward
"""

class ArduinoClientCommandStatus(str, Enum):
    STARTED = "STARTED"
    FINISHED = "FINISHED"
    FAILED = "FAILED"
    TIMEOUT = "TIMEOUT"
    ACK = "ACK"
    CMD_ACK = "CMDACK"
    CMD_NACK = "CMDNACK"

class ArduinoClientCommandResponse():
    def __init__(self, status: str, response: str, request_id: int, executed_command: Optional[str] = None, reboot_required: bool = False) -> None:
        self.status: str = status
        self.response: str = response
        self.request_id: Optional[int] = request_id,
        self.executed_command: Optional[str] = executed_command
        self.reboot_required: bool = reboot_required
    
    def __str__(self):
        if self.executed_command:
            return f"DeviceCommandResponse(status='{self.status}', response={self.response}, executed_command={self.executed_command})"
        else:
            return f"DeviceCommandResponse(status='{self.status}', response={self.response})"

class ArduinoClient():
    """
    <b>An Arduino based client that is done with serial communication</b>

    One instance of ArduinoClient should be created per connected Arduino Board
    NOTE: This an ArduinoClient communicating with an Arduino Megaboard

    Features:
        - CRC32 validation
        - ACK/NACK handling with automatic retries
        - JSON command/response
        - Configurable per-command timeout

    Protocol Summary:
        Host -> Arduino
            crc,request_id,{"process": "...", "argument": [...]}\n

        Arduino -> Host
            CMD_ACK,request_id | CMD_NACK
            or
            crc,request_id,{"status": "...", "value": ...}
    """
    def __init__(self, device_service_id: str, port: str, baudrate: int = 115200, timeout: float = 1.0, 
                 max_port_recovery_attempts: int = 3, max_command_retries: int = 3, ack_timeout: float = 3.0):
        """
        Initialize the ArduinoClient and start background threads
 
        Args:
            port (str): Serial port path such as 'dev/ttyACM0' or 'COM3'
            name (str, optional): Human-readable name, defaults to "Arduino"
            baudrate (int): Baud rate (default 115200)
            timeout (float, optional): Serial read timeout in seconds. Defaults to 1.0
        """
        self.device_service_id: str = device_service_id

        self.PORT: str = port
        self.BAUDRATE: int = baudrate
        self.TIMEOUT: float = timeout
        self.ACK_TIMEOUT: float = ack_timeout 
        self.MAX_PORT_RECOVERY_ATTEMPTS: int = max_port_recovery_attempts
        self.MAX_COMMAND_RETRIES: int = max_command_retries
  
        self.request_id: int = 0
        self._serial: Optional[serial.Serial] = None
        
        self._open_serial()

    # === Serial Initialization ===
    def _open_serial(self):
        try: 
            self._serial = serial.Serial(
                port = self.PORT,
                baudrate = self.BAUDRATE,
                timeout = self.TIMEOUT,
                write_timeout = 0.5
            )
            # 1. Wait for the Arduino to finish bootloader and run setup()
            time.sleep(3)

            # 2. Drain the boot buffer to capture Reset Reason and HW Version
            print(f"[{self.device_service_id}] --- Arduino Mega Boot Diagnostics ---")
            # Listen for lines for up to 2 second
            stop_time = time.time() + 2.0 
            while time.time() < stop_time:
                if self._serial.in_waiting > 0:
                    line = self._serial.readline().decode("utf-8", errors='replace').strip()
                    if not line: continue
                    
                    # Check for HW version
                    if "USING BOARD HW:" in line:
                        hw_version = line.split(":")[-1].strip()
                        print(f"[{self.device_service_id}] Hardware Version Verified: {hw_version}")
                    
                    # If we catch the "READY" line, we know the Arduino is officially through setup()
                    if "READY,REASON:" in line:
                        print(f"[{self.device_service_id}] Arduino setup() complete. Capturing reason...")

                    print(f"[{self.device_service_id}] ARDUINO_BOOT: {line}")

                    # Extend window slightly if we are still receiving lines
                    stop_time = time.time() + 0.3 
                else:
                    time.sleep(0.02)
            print(f"[{self.device_service_id}] -------------------------------------")

            # 4. Final buffer clear before operational loop starts
            #self._serial.reset_input_buffer()
            #self._serial.reset_output_buffer()             

            # 3. Global sync
            self._serial.write(b"ACK,ALL\n")
            self._serial.flush()

            time.sleep(0.5)

            print(f"[{self.device_service_id}] Arduino Client initialized on port: {self.PORT}")
        except Exception as e:
            print(f"[{self.device_service_id}] Failed to open serial port {self.PORT}: {e}")
            raise RuntimeError(f"Failed to open serial port {self.PORT}: {e}")
        
    # === Arduino board reconnect ===
    def _reconnect(self, delay: float = 1.0):
        """Helper to cleanly reset the serial handle after a crash"""
        print(f"[{self.device_service_id}] Reconnecting to Arduino Megabord using port {self.PORT}...")
        try:
            if self._serial and self._serial.is_open:
                self._serial.close()
        except Exception:
            pass

        # Exponential backoff happens here
        time.sleep(delay)

        try:
            self._open_serial()
        except Exception as e:
            print(f"[{self.device_service_id}] Critical: Reconnection to Arduino Megaboard failed: {e}")
            
    # === Request ID creation ===
    def _next_request_id(self) -> int:
        """
        Returns a new request IDs

        IDs reset after 30000 since Arduino int16_t will overflow past 32767
        """
        self.request_id = (self.request_id + 1) % 30000
        return self.request_id

    # === CRC Wrapper ===
    def _compute_crc32(self, payload: bytes) -> int:
        return binascii.crc32(payload) & 0xFFFFFFFF

    def _encode_crc_message(self, request_id: int, payload: str) -> bytes:
        """
        Wrap a raw message with CRC32 protection

        Args:
            message (bytes): Raw message in the form b"<request_id>,{json}"
        
        Returns:
            bytes: Encoded message
                - b"<crc>,<request_id>,{json}\n"
        """
        core_message = f"{request_id},{payload}".encode("utf-8")
        crc = self._compute_crc32(core_message)
        return f"{crc},{request_id},{payload}\n".encode("utf-8")
    
    # === Response decoding ===
    def _decode_response(self, line: str) -> Tuple[bool, int, str]:
        """
        Decode a response frame and verify its CRC

        Args:
            line (str): <crc>,<request_id>,<json>
        
        Returns:
            tuple: (is_valid_crc: bool, request_id: int, json_payload: str)
        """
        try:
            parts = line.split(',', 2)
            if len(parts) < 3: 
                return False, -1, line
            received_crc = int(parts[0])
            request_id_str, payload = parts[1], parts[2]
            check_string = f"{request_id_str},{payload}".encode("utf-8")
            calculated_crc = self._compute_crc32(check_string)
            return received_crc == calculated_crc, int(request_id_str), payload
        
        except Exception:
            print(f"[{self.device_service_id}] Failed to decode line: {line}")
            return False, -1, line
    
    # === Main command sending ===
    def send_command(self, name: str, args: list = None, timeout: float = 3.0) -> ArduinoClientCommandResponse:
        """
        Synchronously send a command and wait for a valid response.

        The caller supplies a high-level command description:
            - name = "run_scale_value"
            - args = [0]
        
        The ArduinoClient constructs the message:
            - crc,request_id,{"process":"read_scale_value","argument":[0]}\n

        Args:
            name (str): Command name
            args (list): Arguments (list)
            timeout (float): Max seconds to wait for response

        Returns:
            - Tuple of (status, value)
                    Example:
                        ("FINISHED", "125.20")
                        ("FAILED", "HARDWARE_OFFLINE")
        """
        command_attempts: int = 0       # Increase to allow backoff to climb if needed
        base_backoff: float = 1.0       # Start back off with 1 second
        reboot_detected: bool = False
        request_id: int = None
        
        while command_attempts < self.MAX_PORT_RECOVERY_ATTEMPTS:
            # Generate a fresh request id and crc message for every attempt/reattempt
            request_id = self._next_request_id()
            payload = json.dumps({
                "process": name,
                "argument": args or []
            })

            print(f"[{self.device_service_id}] process command:{name}, argument(s): {args}")
            message = self._encode_crc_message(request_id, payload)

            # Calculate backoff for this attempt: 1s, 2s, 4s, 8s
            current_backoff: float = base_backoff * (2 ** command_attempts)

            for _ in range(self.MAX_COMMAND_RETRIES):
                try:
                    if not self._serial or not self._serial.is_open:
                        self._open_serial()
                    
                    #self._serial.reset_input_buffer() TODO Remove this line!!!
                    self._serial.write(message)
                    self._serial.flush()
                    
                    # 1. Command Handshake between Client and Server
                    ack_received: bool = False
                    ack_deadline: float = time.time() + self.ACK_TIMEOUT

                    while time.time() < ack_deadline:
                        line = self._serial.readline().decode("utf-8", errors='replace').strip()
                        if ArduinoClientCommandStatus.CMD_ACK.value in line:
                            ack_received = True
                            break

                        elif ArduinoClientCommandStatus.CMD_NACK.value in line:
                            print(f"[{self.device_service_id}] ARDUINO {request_id} CMDNACK: Resending packet...")
                            break

                    if not ack_received:
                        print(f"[{self.device_service_id}] No {ArduinoClientCommandStatus.CMD_ACK.value} received for {request_id}: {payload}, retrying packet...")
                        continue
                    
                    # 2. Wait for Final Status (FINISHED / FAILED)
                    response_deadline: float = time.time() + timeout
                    while time.time() < response_deadline:
                        line = self._serial.readline().decode("utf-8", errors='replace').strip()
                        if not line:
                            continue

                        # Detection: Watchdog reset
                        if "-1,READY" in line:
                            print(f"[{self.device_service_id}] ARDUINO WATCHDOG REBOOT detected during '{name}'!")
                            self._serial.write(b"ACK,ALL\n")
                            reboot_detected = True
                            break

                        valid, response_id, response_payload = self._decode_response(line)
                        if not valid or response_id != request_id:
                            # Ignore stale IDs or bad CRC
                            continue

                        # Valid Status Received, Confirm to the arduino
                        self._serial.write(b"ACK\n")

                        data: dict[str, Any] = json.loads(response_payload)
                        status: str = data.get("status")
                        value: str = data.get("value", "")

                        if status == ArduinoClientCommandStatus.STARTED.value:
                            print(f"[{self.device_service_id}] ARDUINO COMMAND: {request_id} {name} confirmed STARTED.")
                            continue

                        if status in [ArduinoClientCommandStatus.FINISHED.value, ArduinoClientCommandStatus.FAILED.value]:
                            print(f"[{self.device_service_id}] {request_id}: {name} completed with: ({status}, {value})")
                            return ArduinoClientCommandResponse(
                                status=status,
                                response=value,
                                request_id=request_id,
                                executed_command=payload,
                                reboot_required=reboot_detected
                            )

                    if reboot_detected: break

                except Exception as e:
                    print(f"[{self.device_service_id}] ARDUINO Serial error: {e}")
                    break
        
            # If we make it here, we either crashed, rebooted, or ran out of packet retries, 
            command_attempts += 1
            if command_attempts < self.MAX_PORT_RECOVERY_ATTEMPTS:
                self._reconnect(delay = current_backoff)
                reboot_detected = True
        
        return ArduinoClientCommandResponse(
            status="TIMEOUT",
            response="RECOVERY_FAILED",
            request_id = request_id,
            executed_command= json.dumps({"process": name, "argument": args or []}),
            reboot_required=reboot_detected
        )
 
    # === Shutdown ===
    def shutdown(self) -> None:
        """Closes the serial port connection to the Arduino"""
        if self._serial and self._serial.is_open:
            try:
                self._serial.flush()
                self._serial.close()
                print(f"[{self.device_service_id}] Closed serial port connection to Arduino Megaboard on port {self.PORT}...")
            except Exception:
                pass
        self._serial = None


def discover_arduino_board() -> str:
    ports = serial.tools.list_ports.comports()
    for port in ports:
        if not port.serial_number:
            continue

        hwid_lower: str = port.hwid.lower()
        if ARDUINO_MEGA_VID_PID in hwid_lower:

            if port.serial_number == ARDUINO_SERIAL_NUMBER:
                return port.device
            
def run_motor(arduino_client: ArduinoClient, motor: int, duration: float = 1, reverse: bool=False):
    speed = 100
    message = f"Running Motor {motor} forward" if reverse else f"Running Motor {motor} backward"
    print(message)
    arduino_client.send_command(
        name = "run_motor",
        args = [motor, int(reverse), speed, 100, duration],
        timeout=duration + 2
    )
            
if __name__ == "__main__":
    arduino_port = discover_arduino_board()
    arduino_client: ArduinoClient = ArduinoClient(
        device_service_id="TestArduinoDemo",
        port = arduino_port
    )

    plug_to_motors_mapping = {
        1: [0, 1, 2, 3],
        3: [4, 5, 6, 7],
        5: [8, 9, 10, 11]
    }

    PLUG: int = 3   # Change this based on which you plug you are using
    first_motor = plug_to_motors_mapping[PLUG][0]
    second_motor = plug_to_motors_mapping[PLUG][1]
    third_motor = plug_to_motors_mapping[PLUG][2]
    fourth_motor = plug_to_motors_mapping[PLUG][3]

    # Just call these methods for either moving motor forward or backward
    run_motor(arduino_client=arduino_client, motor=fourth_motor, duration=0.25, reverse=True)
    #run_motor(arduino_client=arduino_client, motor=fourth_motor, duration=4, reverse=False)

    arduino_client.shutdown()