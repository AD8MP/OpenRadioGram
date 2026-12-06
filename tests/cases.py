# Test inputs shared by the Python original and the C++ port.
import json
R = dict(number="207", precedence="P", hx_code="HXA HXC HXF", hx_value="50;25", station_origin="AD8MP",
         check_text="ARL 12", place_origin="WARREN MI", time_filed="1830Z", date_filed="DEC 2",
         to_name="JOHN Q SMITH", to_street="23 E OAK DRIVE", to_city="NEWINGTON CT 06111", to_phone="301 555 3470",
         to_email="joe@aol.com", handling="CALL AFTER 5 PM", body="ARL SIXTY SIX HOLIDAY X ARL FORTY SIX SEE YOU 146R52 ATSIGN MAIL DOT EXAMPLE DOT COM X",
         signature="DAVID AD8MP\nWARREN", rcvd_from="W8ABC", rcvd_dt="DEC 2 1900Z", sent_to="K8XYZ", sent_dt="DEC 3 0100Z",
         rx_station="AD8MP", rx_phone="586 555 1212", rx_name="DAVID", rx_email="ad8mp@arrl.net", rx_street="1 MAIN ST", rx_city="WARREN MI 48093",
         exception="", sig_op_note="REPLY VIA AD8MP", rcvd_net="MEN", sent_net="", orig_name="MARY JONES", orig_street="", orig_city="WARREN MI",
         orig_phone="586 555 0000", orig_dt="DEC 2 1800Z", dlvd_name="", dlvd_street="", dlvd_city="", dlvd_phone="", dlvd_dt="",
         locked="", dlvd_method="", dlvd_confirmed="", book_id="")
R2 = dict(R, number="208", body="HAPPY BIRTHDAY X LOVE", check_text="3", hx_code="", hx_value="", to_name="JANE DOE", sent_to="", sent_dt="", dlvd_dt="DEC 4 1500Z", dlvd_method="VOICEMAIL")
R3 = dict(R2, number="209", body="ARL FIFTY", check_text="ARL 2", precedence="TEST EMERGENCY", to_city="SANTA FE NM 87501-1234")
I = dict(number="12", precedence="P", msg_check="7", reply_check="3", incident_name="FLOOD 2026", to_name="J SMITH", to_position="EOC MANAGER",
         from_name="D PETERSON", from_position="RADIO OP", subject="SANDBAGS NEEDED", date_filed="12/03/2026", time_filed="0920L",
         message="NEED 500 SANDBAGS AT MAIN ST BRIDGE X", approved_name="D PETERSON", approved_sig="DMP", approved_position="RADIO OP", msg_sent="X",
         reply="ON THE WAY", replied_name="J SMITH", replied_position="EOC MANAGER", replied_sig="JS", replied_dt="12/03/2026 1015L",
         exception="", reply_exception="", locked="")
texts = ["hello, world.", "146.52", "joe@aol.com", "34-765 main st.", "301-555-3470", "(301) 555.3470", "it's 5% off!",
         "http://www.arrl.org/x", "a.b", "end.", "1.", "#hash & $ = ;", "WWW.ARRL.ORG", "mail@x.org. Next", "rd 5/6 ok?", "“quoted” ’s"]
cases = []
for t in texts:
    for mode in ("at", "addr", "text", "email", "phone"):
        cases.append(["spell_punct", [t, mode, "", False, ""]])
        cases.append(["spell_punct", [t, mode, "", True, ""]])
        for k in (0, len(t)//2, len(t)):
            cases.append(["spell_at_cursor", [t, t[:k], mode, True]])
            cases.append(["spell_at_cursor", [t, t[:k], mode, False]])
    cases.append(["spell_punct", [t, "text", "JOE ATSIGN", False, ""]])
for key in ("precedence", "hx_code", "date_filed", "time_filed", "to_city", "to_phone", "to_street", "place_origin", "to_email", "handling", "number", "signature"):
    for v in ("t e", "a50 c f25", "12/01", "dec 01", "1 december", "18:30z", "6:05 l", "santa fe new mexico 87501", "301-555-3470",
              "23 e oak drive sw", "joe@aol.com", "note: call, then 146.52.", "e", "hxa 50 hxc"):
        cases.append(["arrl_tidy", [key, v]])
for v in ("a c f", "ACF", "hxa hxc", "HXA50 HXC HXF25", "A50 C F25", "HXA 50 HXC", "HXAC", "b24 c d e f g", "zz", "h", "hx", "a,b,c,d"):
    cases += [["hx_box_pairs", [v]], ["hx_box_store", [v]], ["hx_box_typing_ok", [v]], ["hx_codes", [v]]]
for c, d in (("HXA HXB", "50 24"), ("HXA HXF", "50 DEC 25"), ("HXA HXF", "25"), ("HXC HXE", ""), ("HXF HXB", "12/25 6"), ("HXA HXB", "50; 24")):
    cases.append(["hx_pairs", [c, d]])
    cases.append(["hx_text", [dict(R, hx_code=c, hx_value=d)]])
for v in ("12/01", "dec 01", "1 december", "DECEMBER 1, 2026", "13/40", "xyz", "12-3-26", "DEC 3 2026", "3 dec"):
    cases += [["tidy_date", [v]], ["ics_date", [v, 2026]], ["ics_date", [v, False]], ["split_log_date_time", [v + " 1420Z"]], ["split_ics_date_time", [v + " 1420Z"]]]
for v in ("18:30z", "6:05 l", "2415", "1830", "0930EDT"):
    cases += [["tidy_time", [v]], ["time_ok", [v]]]
for v in ("t e", "TEST", "te", "e", "EMER", "r", "x", "TEST R"):
    cases += [["norm_precedence", [v]], ["precedence_typing_ok", [v.upper()]]]
for v in ("SANTA FE NEW MEXICO 87501", "BALTIMORE MARYLAND 21117 DASH 2345", "NEW YORK NEW YORK", "WARREN MI"):
    cases += [["states_to_codes", [v]], ["split_city_zip", [v]], ["zip_problem", [v]], ["city_state", [v]], ["place_from_city", [v]]]
for v in ("NEWINGTON CT 06111", "WARREN MI 48093", "WARREN OH 48093", "TORONTO ON M5V 2T6", "X 00000", "X 1234", "HAGATNA GU 96910"):
    cases += [["zip_problem", [v]], ["address_state", [v]]]
for b in (R["body"], "ARL SEVENTY 146R52 USB 1830 DEC 2 X THANKS", "ARL FORTY SEVEN 34 SMYTHE 12/2 1420Z X", "QUOTE HI QUOTE OPENPAREN OK CLOSEPAREN DASH YES",
          "HTTP COLON SLASH SLASH WWW DOT ARRL DOT ORG"):
    cases.append(["plain_english", [b]])
for n in (1, 19, 20, 46, 99, 100, 123):
    cases.append(["number_words", [n]])
for rec in (R, R2, R3):
    for fn in ("format_radiogram", "winlink_radiogram_text", "voice_radiogram_text", "rri_note", "delivery_problem", "crc_of", "pdf_radiogram"):
        cases.append([fn, [rec]])
    cases.append(["delivery_status", [rec, "Eastern (UTC-5)", "2026-12-03T12:00:00"]])
    cases.append(["delivery_status", [rec, "UTC", "2026-12-02T20:00:00"]])
    for kind in ("undeliverable", "delivered", "relayed"):
        cases.append(["service_text", [kind, rec, "phone incorrect x no listing", "", ""]])
cases += [["book_text", [[R, R2, R3], "B1"]], ["voice_book_text", [[R, R2, R3], "END MORE"]], ["book_problems", [[R, R2, R3]]], ["book_summary", [[R, R2]]],
          ["voice_book_text", [[R2, dict(R2, number="300")], "END NO MORE"]], ["book_text", [[R2, dict(R2, number="300")], ""]]]
for fn in ("format_ics213", "voice_ics213_text", "winlink_ics213_text", "ics_fields", "ics_ref", "pdf_ics213", "ics_crc_of"):
    cases.append([fn, [I]])
cases.append(["ics_radiogram_lines", [I, {"rx_station": "AD8MP", "rx_city": "WARREN MI 48093"}]])
for col, vals in (("num", ["12", "SVC 3", "A5", "", "100"]), ("date", ["DEC 2", "2 NOV", "11/30", "x"]), ("due", ["LOST", "5H", "2D", "40M", "DLVD"]), ("book", ["B3 2/3", "B10 1/2", ""]), ("time", ["1830Z", "", "0900"])):
    cases.append(["sort_order", [col, vals]])
json.dump(cases, open("/home/user/orc/tests/cases.json", "w"))
print(len(cases))
