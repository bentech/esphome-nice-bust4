#include "protocol.h"
#include "robus_diagnostics.h"

#include <cassert>
#include <iostream>
#include <string>

using namespace esphome::bus_t4;

static void check_stream(const Bytes &frame) {
  FrameReader reader;
  for (auto byte : Bytes{0xAA, 0x00, 0x00}) assert(!reader.push(byte));
  for (int pass = 0; pass < 2; ++pass) {
    for (size_t i = 0; i < frame.size(); ++i) assert(reader.push(frame[i]) == (i + 1 == frame.size()));
    assert(reader.frame() == frame);
  }
}

static void check_robus_diagnostics() {
  // A reply arrives one tick after the loop sampled the clock.
  assert(!poll_due(100, 101, 30000));
  assert(!poll_due(30099, 100, 30000));
  assert(poll_due(30100, 100, 30000));
  assert(!poll_due(0x00000001, 0xFFFFFFF0, 500));
  assert(poll_due(0x00000200, 0xFFFFFFF0, 500));

  RobusDiagnostics diag;
  assert(std::isnan(diag.voltage.read(0)));
  // Recorded replies from ROBUSR10 FG01c with the gate fully closed.
  auto replay = [&](const char *raw) {
    const auto frame = parse_hex(raw);
    check_stream(frame);
    assert(frame[12] == frame.size() - 16 && frame[13] == NOERR);
    diag.update(frame[10], Bytes(frame.begin() + 14, frame.end() - 2), 100);
  };
  replay("55.1B.00.66.00.03.08.14.79.04.D1.19.0E.00.01.00.02.00.00.03.00.00.00.00.00.02.01.00.C1.1B");
  assert(std::string(diag.limit_state(101)) == "Closed");
  assert(std::string(diag.stop_state(101)) == "Normal");
  replay("55.28.00.66.00.03.08.21.4C.04.D0.19.1B.00.11.00.81.00.00.00.00.00.00.00.00.7F.01.00."
         "00.00.00.00.00.01.00.C0.00.00.00.00.00.F9.28");
  assert(std::string(diag.photo_state(101)) == "On");
  Bytes photo(27);
  photo[2] = 1;
  diag.update(DIAG_BB, photo, 110);
  assert(std::string(diag.photo_state(110)) == "Off");
  photo[6] = 1;
  diag.update(DIAG_BB, photo, 120);
  assert(std::string(diag.photo_state(120)) == "Fault");
  photo[12] = 0x80;
  diag.update(DIAG_BB, photo, 130);
  assert(std::string(diag.photo_state(130)) == "Standby");
  assert(std::string(diag.stop_state(130)) == "Normal");
  assert(std::string(diag.photo_state(150130)) == "Unknown");
  replay("55.29.00.66.00.03.08.22.4F.04.D2.19.1C.00.00.00.00.00.00.00.00.03.00.23.00.00.00.00.00.16."
         "00.00.00.00.00.00.00.00.00.00.00.00.E5.29");
  assert(diag.voltage.read(100) == 35 && diag.temperature.read(100) == 22);
  replay("55.11.00.66.00.03.08.0A.67.04.B2.19.04.00.00.00.0A.2A.8B.11");
  replay("55.11.00.66.00.03.08.0A.67.04.B1.19.04.00.00.00.1B.58.EB.11");
  replay("55.0E.00.66.00.03.08.07.6A.04.81.19.01.00.1E.83.0E");
  assert(diag.count.read(101) == 2602 && diag.threshold.read(101) == 7000 && diag.pause.read(101) == 30);

  diag.update(INF_IO, {1, 0, 1}, 200);
  diag.update(DIAG_PAR, Bytes(28, 0xFF), 200);
  assert(std::string(diag.limit_state(200)) == "Closed");
  assert(std::string(diag.stop_state(150100)) == "Unknown");
  assert(std::isnan(diag.temperature.read(150100)));
  Bytes inputs(14);
  inputs[2] = 0x41;
  diag.update(INF_IO, inputs, 300);
  assert(std::string(diag.limit_state(300)) == "Open");
  assert(std::string(diag.stop_state(300)) == "Triggered or fault");
  assert(std::string(diag.photo_state(300)) == "Standby");
  Bytes hardware(28);
  hardware[14] = 0x80;
  hardware[15] = 5;
  diag.update(DIAG_PAR, hardware, 0xFFFFFFF0);
  assert(diag.temperature.read(20) == -5);
}

static void check_monitoring() {
  RobusDiagnostics d;
  d.input_info(parse_hex("01.81.E1.41.0E.0F.07.43.00.0D.FF.FF.FF.FF.3C.1F.FF.01.00"));
  Bytes io = parse_hex("01.00.02.00.00.03.00.00.00.00.00.02.01.00");
  d.update(INF_IO,io,1000);
  assert(d.output_mask == 13 && d.supply_mask == 60 && d.stop_trips == 0);
  assert(std::string(d.stop_type(1000)) == "Normally closed");
  d.clock_seconds = 1234567890;
  io[0]=0;
  io[4]=5;
  io[9]=8;
  d.update(INF_IO,io,3000);
  d.update(INF_IO,io,5000);
  assert(d.last_stop == d.clock_seconds && d.stop_trips == 1);
  assert(d.outputs.read(5000)==5 && d.supply.read(5000)==8);
  Bytes photo(27);
  photo[2]=1;
  d.update(DIAG_BB,photo,1000);
  photo[11]=photo[19]=1;
  d.update(DIAG_BB,photo,3000);
  assert(d.photo_changes==1 && d.last_photo==d.clock_seconds);
  photo[11]=0;
  d.update(DIAG_BB,photo,20000);
  assert(d.photo_changes==1);
  d.update(OUT1,{5},1000);
  d.update(INF_P_OPN3,{0x0f,0xa0},1000);
  d.update(SPEED_CLS,{60},1000);
  assert(d.preset[2].value==4000 && d.drive_speed[1].value==60);
  assert(std::string(d.assignment(0,2000))=="Flashing lamp");
  auto &t=d.travel;
  assert(std::isnan(t.away_seconds(0)) && std::isnan(t.elevated()));
  t.observe(CLOSED,1000);
  uint32_t now=2000;
  for(int i=0;i<8;++i) {
    t.observe(STA_OPENING,now);
    for(int j=0;j<10;++j) t.sample(i<5 ? 20.0f : 35.0f,34.0f);
    t.observe(OPENED,now+10000);
    assert(t.away_seconds(now+11000)==11);
    t.observe(STA_CLOSING,now+12000);
    for(int j=0;j<10;++j) t.sample(j<5 ? 25.0f : 35.0f,34.0f-float(j%3));
    t.observe(CLOSED,now+22000);
    assert(t.minimum_voltage==32 && t.average==30 && t.peak==35);
    now+=24000;
  }
  assert(t.journeys==16 && t.elevated()==1 && t.opening_load.baseline==20 && t.closing_load.baseline==30);
  t.observe(STA_OPENING,now);
  t.observe(OPENED,now+3000);
  assert(std::isnan(t.average) && std::isnan(t.peak));
  t.observe(STA_CLOSING,now+5000);
  t.observe(STA_OPENING,now+7000);
  assert(t.reversals==1 && t.close_interrupted);
  t.observe(STOPPED,now+10000);
  assert(t.stops==1);
  t.observe(CLOSED,now+11000);
  assert(!t.close_interrupted && t.journeys==17);
  d.disconnected();
  assert(d.losses==1 && d.travel.journeys==17 && d.stop_trips==1);
  assert(std::isnan(d.travel.away_seconds(now+12000)) && std::isnan(d.outputs.value));
}

static void check_auto_close_pause() {
  // Two round trips. Only the second pause spans a 30-second status query.
  TravelTimes t;
  t.observe(CLOSED, 0);
  t.observe(STA_OPENING, 1000);
  t.observe(OPENED, 29500);
  t.observe(STA_CLOSING, 40600);
  t.observe(CLOSED, 69000);
  assert(t.journeys == 2);
  t.observe(STA_OPENING, 100000);
  t.observe(OPENED, 128600);
  t.observe(STA_PAUSED, 158600);
  t.observe(STA_CLOSING, 163000);
  t.observe(STA_CLOSING, 173000);
  t.observe(CLOSED, 191300);
  assert(t.journeys == 4 && t.closing == 28.3f && t.stops == 0);
  assert(std::string(t.last_trip) == "Closed");

  // A partial run, a stop in motion and a pause after startup must not
  // create an endpoint, even if a closing report follows.
  t.observe(STA_OPENING, 200000);
  t.observe(STOPPED, 208000);
  t.observe(STA_PAUSED, 209000);
  t.observe(STA_CLOSING, 210000);
  t.observe(CLOSED, 224000);
  assert(t.journeys == 4 && t.stops == 1);
  TravelTimes joined;
  joined.observe(STA_PAUSED, 1000);
  joined.observe(STA_CLOSING, 2000);
  joined.observe(CLOSED, 30000);
  assert(joined.journeys == 0);
  joined.observe(OPENED, 40000);
  joined.observe(0x01, 70000);
  joined.observe(STA_CLOSING, 71000);
  joined.observe(0x01, 76000);
  joined.observe(STA_CLOSING, 77000);
  joined.observe(CLOSED, 105000);
  assert(joined.journeys == 0 && joined.stops == 1);
  joined.observe(OPENED, 110000);
  joined.observe(0x01, 140000);
  joined.observe(STA_CLOSING, 141000);
  joined.observe(CLOSED, 169000);
  assert(joined.journeys == 1);
}

static void check_motor_health() {
  RobusDiagnostics diag;
  const auto info = parse_hex("55.2E.00.66.00.03.08.27.4A.04.D2.09.21.00.02.81.E2.41.0E.80.00.80.00.80.00.80.64."
                              "80.00.80.64.00.00.80.00.00.00.00.00.80.64.00.00.80.00.00.00.34.2E");
  check_stream(info);
  Bytes motor(28);
  motor[3] = 19;
  motor[11] = 39;
  motor[21] = 72;
  diag.update(DIAG_PAR, motor, 20);
  assert(std::isnan(diag.torque.read(20)) && std::isnan(diag.speed.read(20)));
  diag.hardware_info(Bytes(info.begin() + 14, info.end() - 2));
  diag.update(DIAG_PAR, motor, 50);
  assert(diag.speed.dynamic(50) == 72 && diag.torque.dynamic(50) == 39);
  assert(diag.countdown.dynamic(50) == 19 && std::isnan(diag.countdown.dynamic(4050)));
  motor[11] = 101;
  motor[21] = 0;
  diag.update(DIAG_PAR, motor, 100);
  assert(std::isnan(diag.torque.read(100)) && diag.speed.dynamic(4100) == 0);
  diag.update(T_VAL, {0, 0, 0x1b, 0x58}, 100);
  assert(std::isnan(diag.remaining(100)));
  diag.update(P_COUNT, {0, 0, 0x0a, 0x2a}, 100);
  assert(diag.remaining(101) == 4398);
  diag.update(P_COUNT, {0, 1, 0, 0}, 200);
  assert(diag.remaining(201) == 0 && std::isnan(diag.remaining(150100)));

  const auto slots = parse_hex("55.15.00.66.00.03.08.0E.63.04.DA.19.08.00.00.00.00.00.00.00.00.00.CF.15");
  check_stream(slots);
  diag.update(MANEUVER_LOG, Bytes(slots.begin() + 14, slots.end() - 2), 100);
  assert(diag.history == "Unverified (all zero)" && std::isnan(diag.obstructions.read(100)));
  diag.update(MANEUVER_LOG, {0, 1, 2, 3, 4, 6, 7, 10}, 200);
  assert(diag.obstructions.read(201) == 1);
  assert(diag.history == "OK | BlueBUS | Photocell | Obstacle | STOP | Duty limit | Electrical | Encoder obstacle");
  diag.update(MANEUVER_LOG, {1, 2, 3}, 250);
  assert(diag.obstructions.read(251) == 1);
  diag.update(MANEUVER_LOG, {1, 2, 4, 5, 6, 7, 8, 9}, 300);
  assert(diag.obstructions.read(301) == 0);
  diag.update(MANEUVER_LOG, {42, 0, 0, 0, 0, 0, 0, 0}, 400);
  assert(std::isnan(diag.obstructions.read(400)));
  assert(std::string(diag.history_state(150400)) == "Unknown");
  Bytes io(14);
  io[10] = 0xE6;
  diag.update(INF_IO, io, 500);
  assert(diag.errors.read(500) == 6);

  TravelTimes t;
  t.observe(STA_OPENING, 2000);
  t.observe(OPENED, 10000);  // Joined an opening in progress.
  assert(std::isnan(t.opening));
  t.observe(CLOSE | 0x80, 11000);
  t.observe(STA_CLOSING, 15000);
  t.observe(CLOSED, 39000);
  assert(t.closing == 28);
  t.observe(OPEN | 0x80, 40000);
  t.observe(STA_OPENING, 42000);
  t.observe(OPENED, 69000);
  assert(t.opening == 29);
  t.observe(STA_CLOSING, 70000);
  t.observe(STOPPED, 74000);
  t.observe(STA_CLOSING, 78000);
  t.observe(CLOSED, 90000);
  assert(t.closing == 28);
  t.observe(STA_OPENING, 91000);
  t.observe(STA_CLOSING, 94000);
  t.observe(CLOSED, 97000);
  assert(t.closing == 28 && t.opening == 29);
}

int main() {
  check_auto_close_pause();
  check_motor_health();
  check_monitoring();
  check_robus_diagnostics();
  // STOP from img/uart_stop_cmd.png, plus the original project's example frames.
  const Bytes stop{0x55, 0x0C, 0x00, 0x03, 0x00, 0x81, 0x01, 0x05, 0x86, 0x01, 0x82, 0x02, 0x64, 0xE5, 0x0C};
  assert(control_frame(3, 0x81, STOP) == stop);
  assert(control_frame(3, 0x81, SBS) == parse_hex("55 0c 00 03 00 81 01 05 86 01 82 01 64 e6 0c"));
  assert(control_frame(3, 0x581, OPEN) == parse_hex("55 0c 00 03 05 81 01 05 83 01 82 03 64 e4 0c"));
  assert(control_frame(3, 0x581, CLOSE) == parse_hex("55 0c 00 03 05 81 01 05 83 01 82 04 64 e3 0c"));
  const auto get = info_frame(3, 0x66, FOR_CU, DIAG_BB, GET);
  assert(get == parse_hex("55.0D.00.03.00.66.08.06.6B.04.D0.99.00.00.4D.0D"));
  const auto set = info_frame(3, 0x81, FOR_CU, 0x0B, SET, 0, {1});
  assert(set == parse_hex("55.0E.00.03.00.81.08.07.8D.04.0B.A9.00.01.01.A6.0E"));
  assert(read_word(&set[2]) == 3 && read_word(&set[4]) == 0x81);
  check_stream(stop);
  check_stream(get);
  check_stream(set);

  // Robus opening acknowledgement and position reports from img/log2.png.
  check_stream(parse_hex("55.0E.FF.01.00.03.01.07.FB.04.02.83.00.00.00.85.0E"));
  const auto moving = parse_hex("55.0E.FF.01.00.03.01.07.FB.04.40.02.05.2B.00.68.0E");
  check_stream(moving);
  assert(moving[11] == STA_OPENING && read_word(&moving[12]) == 1323);
  check_stream(parse_hex("55.0E.FF.01.00.03.01.07.FB.04.40.02.05.8E.00.CD.0E"));

  for (const auto *text : {"", " ", "01F", "A.B", "FFxx", "0x11", "12-ZZ", "000102"})
    assert(parse_hex(text, 2).empty());
  assert(parse_hex("abcd") == parse_hex("AB:cd"));
  assert(parse_hex(std::string(MAX_FRAME * 2, 'A')).size() == MAX_FRAME);
  assert(parse_hex(std::string(MAX_FRAME * 2 + 2, 'A')).empty());
  assert(!valid_frame({}));
  for (size_t i = 0; i < set.size(); ++i) {
    Bytes damaged = set;
    damaged[i] ^= 1;
    assert(!valid_frame(damaged));
    assert(!valid_frame(Bytes(set.begin(), set.begin() + i)));
    FrameReader reader;
    for (auto byte : damaged) assert(!reader.push(byte));
    reader.reset();  // The UART idle timeout discards a truncated frame.
    for (auto byte : stop) reader.push(byte);
    assert(reader.frame() == stop);
  }

  // A length byte of 255 represents 258 bytes on the wire.
  for (size_t n = 0; n <= MAX_PAYLOAD; ++n) {
    const auto packet = info_frame(0x12AB, 0x34CD, FOR_CU, AUTOCLS, SET, 7, Bytes(n, 0x55));
    assert(packet.size() == n + 16 && packet[12] == 7 && packet[13] == n);
    assert(read_word(&packet[2]) == 0x12AB && read_word(&packet[4]) == 0x34CD);
    check_stream(packet);
  }
  assert(info_frame(1, 2, FOR_CU, AUTOCLS, SET, 0, Bytes(MAX_PAYLOAD + 1)).empty());
  std::cout << "Bus T4 protocol tests passed\n";
}
