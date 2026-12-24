#!/usr/bin/env python3
"""Negativni kontroly sim/tb_top_v3.sv (protokol v3, top_v3): kazda mutace RTL (docasna kopie src/ ve vystupnim adresari,
repo se nemeni) musi test SHODIT. Bezi paralelne (kazda mutace = jedna simulace 3..15 min).
Pouziti: python3 sim/mut_top_v3.py <koren FPGA modulu> <vystupni adresar> [jmeno ...] [-j N]
         python3 sim/mut_top_v3.py <koren FPGA modulu> --selftest   (jen kontrola kotev, bez simulace)
2026-10-24: kotvy VSECH vybranych mutaci se zkontroluji (v kodu prave jednou) PRED prvni simulaci (L-0224); mutace muze mit
vic nahrad (seznam dvojic misto jedne kotvy)."""
import os, re, shutil, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor

root = os.path.abspath(sys.argv[1])
selftest = len(sys.argv) > 2 and sys.argv[2] == '--selftest'
out = None if selftest else os.path.abspath(sys.argv[2])
args = [] if selftest else sys.argv[3:]
jobs = 8
if '-j' in args:
    i = args.index('-j'); jobs = int(args[i + 1]); del args[i:i + 2]
only = set(args)
sim, src = os.path.join(root, 'sim'), os.path.join(root, 'src')

TDC = ['-DSIM_LUT_PS=800', '-DSIM_IDX', '-DSIM_TAP_MEAN=39', '-DSIM_TAP_SPREAD=15', '-DSIM_BREAK_IDX=268', '-DSIM_TOP']
MODE = {0: ['-DSIM_AUTOCAL', '-DTB_NFR=8', '-DTB_FB=13.300161e6'], 1: ['-DSIM_AUTOCAL', '-DTB_MODE=1', '-DSIM_RAW=4'], 2: ['-DTB_MODE=2'],
        3: ['-DSIM_AUTOCAL', '-DTB_MODE=3', '-DTB_FA=5.0e6', '-DTB_WA=37300.0'],
        4: ['-DSIM_AUTOCAL', '-DTB_MODE=4', '-DTB_FB=143.300173e6'],
        5: ['-DSIM_AUTOCAL', '-DTB_MODE=5', '-DDEEP_RAW'], 6: ['-DSIM_AUTOCAL', '-DTB_MODE=5', '-DTB_PS_LATE', '-DDEEP_RAW'],
        7: ['-DSIM_AUTOCAL'], 8: ['-DSIM_AUTOCAL', '-DTB_NFR=8', '-DTB_FB=16.100161e6'], 9: [], 10: [],
        11: ['-DTB_MODE=2', '-DTB_CALPIN', '-DTB_FB=11.603104e6'], 12: [],
        13: ['-DSIM_AUTOCAL', '-DTB_MODE=6', '-DTB_FB=11.603104e6']}
# 2026-10-31: rezim 13 = topv3pinq (kratky test kalibrace z pinu, tabulku pocita FPGA) -- rezim 11 trva hodiny
# 2026-10-31: rezim 11 = topv3pin (FW 0x0509: vyrobni kalibrace + rekalibrace B ze vstupniho pinu, B 11,603104 MHz)
# 2026-10-24: rezim 0 = B 13,300161 MHz (rozestup hran stridave 7 a 8 taktu -> FIFO indexu drzi DVE znacky,
# FIFO hloubky 1 se projevi); rezim 8 = B 16,100161 MHz (rozestup 6/7 taktu) pro mutace znacky o 2 takty driv
# 2026-10-24: rezim 7 = cileny test tb_hold_inv (ztrata hodin, predelicka, zdroj B; invarianty kopii)
# 2026-10-25: rezim 9 = cileny test tb_seg_dsp (seg_chan3 SUM_DSP = 1 proti SUM_DSP = 0, cas a index pres preteceni 2^40)
# 2026-10-25: rezim 10 = cileny test tb_tdc3_eq (tdc_chan3 proti tdc_chan z tdc.v takt po taktu, tabulka s amt = 1 na tretine
# kodu; v testech topv3* maji amt = 1 jen nejnizsi kody s x14 = 0, ktere merene hrany nevyvolaji)
TBS = {7: ('tb_hold_inv', 'tb_hold_inv.sv'), 9: ('tb_seg_dsp', 'tb_seg_dsp.sv'), 10: ('tb_tdc3_eq', 'tb_tdc3_eq.sv'),
       12: ('tb_calpin', 'tb_calpin.sv')}
# 2026-10-31: rezim 12 = cileny test tb_calpin (kanal tdc_chan3: sber histogramu z pinu / z ring oscilatoru, ~1 min)
# (jmeno, soubor v src/, puvodni text, mutace, rezim testbenche)
M = [
    # (konstantni posun indexu, napr. push = tq1, je EKVIVALENTNI mutant: vyrusi se ve vsech rozdilech -- netestuje se)
    # 2026-12-23: data (fh/fs) a plneni (fn) jsou od 2026-11-29 ve dvou vetvich -> mutace ma dve nahrady
    ('FIFO hloubky 1', 'v3_core.v', [("                else if (fn == 2'd1) fs <= xcnt;", "                else if (fn == 2'd1) fh <= xcnt;"),
                                     ("                    else if (fn == 2'd1) fn <= 2'd2;", "                    else if (fn == 2'd1) fn <= 2'd1;")], None, 0),
    # 2026-10-25 (soucty v ALU54D primo z tm - t0): drive vypujcka mezi polovinami rozdilu, ted preteceni 40b casu mezi t0 a tm
    # (bit 40 operandu A) -- nastava jednou za 2^40 jednotek = 0,67 s, chyti ho tb_seg_dsp (rezim 9, cas pres preteceni)
    ('rozdil t: bez vypujcky', 'v3_core.v', "        wire        wt = t0[39] & ~tm[39];", "        wire        wt = 1'b0;", 9),
    ('rozdil x: bez preteceni', 'v3_core.v', "        wire        wx = x0[39] & ~xm[39];", "        wire        wx = 1'b0;", 9),
    # 2026-10-25 (kruh v 16 SDPB): slovo 3 kanalu A (drive vyber wsel pro oba kanaly)
    ('zaznam: slovo T0 = SX', 'v3_core.v', "                       a_t0[31:0],                       // 3", "                       a_sx[31:0],                       // 3", 0),
    # 2026-10-24: take = pop & ~hold & nfc (nfc = registr ~freeze & ~clear z v3_ring) -> stejna chyba vyjadrena vstupy freeze/clear
    ('znacka v taktu clear se pricte', 'v3_core.v', "    wire       take = pop & ~hold & nfc;",
     "    wire       take = pop & ~hold & ~freeze;", 0),
    ('freeze se nepouzije', 'v3_core.v', "    wire       take = pop & ~hold & nfc;", "    wire       take = pop & ~hold & ~clear;", 0),
    ('kontrolni pocitani bez hran', 'v3_core.v', "        ce  <= cp2 & ~cp3 & cnt_en;", "        ce  <= 1'b0;", 0),
    # 2026-10-25 (kruh v 16 SDPB): zaznam B se cte z bloku kanalu A (drive se B zapsal na misto A)
    ('zaznam B do slotu A', 'v3_core.v', "    always @(posedge rclk) rs <= raddr[5:2];", "    always @(posedge rclk) rs <= {1'b0, raddr[4:2]};", 0),
    ('ACK se ignoruje', 'app_v3.v', "                                rec_ack <= {rx_p1, rx_p0};", "                                rec_ack <= rec_ack;", 0),
    ('CRC bloku 0 se nekontroluje', 'app_v3.v', "rx_b1 != VER || !rx_blk_ok[0]) begin", "rx_b1 != VER) begin", 0),
    ('delka transakce se nekontroluje', 'app_v3.v', "                if (!rx_len_ok) begin", "                if (1'b0) begin", 0),
    ('stranka bez posunu bloku', 'app_v3.v', "a_pbase + ((blk == 2'd1) ? 16'd0 : (blk == 2'd2) ? 16'd84 : 16'd168)", "a_pbase", 0),
    ('preteceni: REC_ACK se neposune', 'app_v3.v',
     "if (state != S_ASM && fill16 > RING_USE[15:0]) begin rec_ack <= rec_head - RING_USE[15:0]; ovf <= 1'b1; end", "", 1),
    ('potvrzeni tabulky bez masky', 'top_v3.v', ".lw_commit(lw_cm_p & cmk2[1])", ".lw_commit(lw_cm_p)", 2),
    # 2026-10-25: tdc_chan3 (v3 kopie tdc_chan v v3_core.v) -- mutace kanalu TDC ted v kopii, kterou top_v3 pouziva
    ('tabulka do aktivni banky', 'v3_core.v', "    wire          bwr     = (BANKS != 0) ? ~bank_r : 1'b0;", "    wire          bwr     = (BANKS != 0) ? bank_r : 1'b0;", 2),
    # TSPIPE (rozlozeni 2026-10-23): platnost o takt driv nez ts_ps -> znacka predchozi spustene hrany s indexem teto.
    # (horni cast z tr* o takt pozdeji = konstantni posun vsech znacek a dolni cast z lut_q3 o takt pozdeji = tataz polozka
    # tabulky, kod se drzi >= 5 taktu -> ekvivalentni mutanty, netestuji se)
    ('znacka: ts_valid o takt driv', 'v3_core.v', "        ts_valid <= (TSPIPE != 0) ? tv_w : tv_z;", "        ts_valid <= tv_z;", 0),
    ('znacka: ts_valid o 2 takty driv', 'v3_core.v', "        ts_valid <= (TSPIPE != 0) ? tv_w : tv_z;", "        ts_valid <= tv_y;", 8),
    # E4 (FW 0x0502): jemny cas 1PPS -- obracene poradi bitu IDES8, bez t_rel (osa PCLK), jemny cas se nepouzije
    ('IDES8: obracene poradi bitu', 'v3_core.v', "    parameter Q0_FIRST = 1 ", "    parameter Q0_FIRST = 0 ", 0),
    ('1PPS: bez t_rel', 'v3_core.v', "        hl  <= p_ts[10:3] + t_rel;",
     "        hl  <= p_ts[10:3];", 0),
    ('1PPS: jemny cas se nepouzije', 'v3_core.v', "pts_l <= f_ts; pfl_l <= 8'd3;", "pts_l <= {c_tick, 14'd0}; pfl_l <= 8'd3;", 0),
    # E5 (FW 0x0503): predelicka -- zaznam bez log2 P (CH 6:4), sonda /8, SET_CONFIG 0x07 prohozeny kanal
    ('predelicka: zaznam bez P', 'v3_core.v', "    assign o_presc = p_seg;", "    assign o_presc = 3'd0;", 4),
    ('predelicka: sonda /8', 'v3_core.v', "        s <= {s[1:0], c[3]};", "        s <= {s[1:0], c[2]};", 4),
    ('SET_CONFIG 0x07: prohozeny kanal', 'app_v3.v', "8'h07: if (rx_p1[0]) pr_b_req", "8'h07: if (!rx_p1[0]) pr_b_req", 4),
    # FW 0x0504: soucty v DSP -- bez vynulovani na zacatku segmentu, pricitani o takt driv (horni cast rozdilu jeste stara)
    # 2026-10-25 (soucty v ALU54D primo z xm/tm): bez RESET = clear; pricitani o takt driv (v taktu take nesou xm / tm jeste
    # predchozi znacku)
    ('DSP: soucty bez clear', 'v3_core.v', [("            .CLK(clk), .CE(v1 | clr_d), .RESET(clr_d), .DOUT(sx_q), .CASO());",
                                            "            .CLK(clk), .CE(v1), .RESET(1'b0), .DOUT(sx_q), .CASO());"),
                                           ("            .CLK(clk), .CE(v1 | clr_d), .RESET(clr_d), .DOUT(st_q), .CASO());",
                                            "            .CLK(clk), .CE(v1), .RESET(1'b0), .DOUT(st_q), .CASO());")], None, 0),
    ('DSP: pricita o takt driv', 'v3_core.v', [("            .CLK(clk), .CE(v1 | clr_d), .RESET(clr_d), .DOUT(sx_q), .CASO());",
                                               "            .CLK(clk), .CE(take | clr_d), .RESET(clr_d), .DOUT(sx_q), .CASO());"),
                                              ("            .CLK(clk), .CE(v1 | clr_d), .RESET(clr_d), .DOUT(st_q), .CASO());",
                                               "            .CLK(clk), .CE(take | clr_d), .RESET(clr_d), .DOUT(st_q), .CASO());")], None, 0),
    # FW 0x0505: PSRAM -- cteni bez RWDS (kazdy takt), bez kalibrace latence zapisu, okno bez posunu adresy
    ('PSRAM: cteni bez RWDS', 'v3_core.v', "                    end else if (rs[1] ^ rs[0]) begin         // RWDS",
     "                    end else if (1'b1) begin         // RWDS", 5),
    ('PSRAM: pevna latence zapisu', 'v3_core.v', "    wire [7:0] wait_b = W0 + {3'd0, (cal ? ctry : wsel)};", "    wire [7:0] wait_b = W0 + {3'd0, wsel};", 5),
    ('PSRAM: okno bez posunu adresy', 'v3_core.v', "wra <= ar2[10:0] * 22'd3072;", "wra <= 22'd0;", 5),
    # audit 2026-10-23 F-0262: RWDS = 1 behem CA (priznak latence) -> bez zbrojeni je konec priznaku prvni "bajt"
    # F-0264: kalibrace nezkousi fazi 1 (vystup PSRAM neplatny pri vzorku na nabezne hrane)
    ('PSRAM: jen faze cteni 0', 'v3_core.v', "else if (ctry == 5'd31) begin rph <= 1'b1;", "else if (ctry == 5'd31) begin rph <= 1'b0;", 6),
    # F-0266: rezim 0 bez vyluky (behem hlubokeho zaznamu prepne kanal a pise do BSRAM), STOP se neprovede
    ('RAW: rezim 0 bez vyluky', 'v3_core.v', "if (md2 == 2'd0 && !drun && !wl) begin", "if (md2 == 2'd0) begin", 5),
    ('RAW: bez STOP', 'v3_core.v', "else if (md2 == 2'd1 && drun) begin dfin <= 1'b1; dacc <= dacc + 4'd1; end",
     "else if (md2 == 2'd1 && drun) begin end", 5),
    # F-0268: okno ceka na vsech 512 znacek (bez odpovedi PSRAM se zasekne)
    ('PSRAM: okno ceka na vsechny bajty', 'v3_core.v', "            if (wb == 5'd24 && p_free) begin\n", "            if (wb == 5'd24 && p_free && widx == 10'd512) begin\n", 5),
    ('RAW: bez priznaku mezer', 'v3_core.v', "(drun && !dfin)) && (ch ? gap_b : gap_a)) dgap <= 1'b1;", "(drun && !dfin)) && (ch ? gap_b : gap_a)) dgap <= 1'b0;", 5),
    ('PSRAM: cteni bez zbrojeni RWDS', 'v3_core.v', "                    if (!rarm) begin\n", "                    if (1'b0) begin\n", 5),
    ('B z pinu A: znacka P_B', 'top_v3.v', ".nfc(nfc_b), .presc(pr_b_eff),", ".nfc(nfc_b), .presc(pr_b),", 3),   # 2026-10-24: port nfc
    # audit 2026-10-23 (FW 0x0506): nove cesty
    # 2026-10-25 (kruh v 16 SDPB): drive se jednickovy vyber slova neposouval (vsechna slova = slovo 0); ted vyber bloku
    # pri cteni stoji na slove 0
    ('ring: jednickovy vyber bez rotace', 'v3_core.v', "    always @(posedge rclk) rs <= raddr[5:2];", "    always @(posedge rclk) rs <= {raddr[5], 3'd0};", 0),
    ('ring: odpocet bez vypujcky hornich 11 b', 'v3_core.v', "            chi <= chi - 11'd1;", "            chi <= chi;", 0),
    ('1PPS: seq > 1 vzdy', 'v3_core.v', "seq_nz <= 1'b1; seq_gt1 <= seq_nz;", "seq_nz <= 1'b1; seq_gt1 <= 1'b1;", 0),
    ('B zdroj ignorovan', 'top_v3.v', "    wire        sig_b = (bs2[0] ? ch_a : div_b) ^ bs2[1];", "    wire        sig_b = div_b;", 3),
    # 2026-11-27 (FW 0x050D): volba hrany A
    ('A hrana ignorovana', 'top_v3.v', "    wire        sig_a = div_a ^ bs2[2];", "    wire        sig_a = div_a;", 3),
    ('A hrana: echo bez bitu 5', 'app_v3.v', "8'd66: hb = {2'd0, bsrc[2], bsrc[1], bsrc[0],", "8'd66: hb = {3'd0, bsrc[1], bsrc[0],", 3),
    ('A hrana: SET_CONFIG bere jen 2 bity', 'app_v3.v', "8'h09: bsrc <= rx_p1[2:0];", "8'h09: bsrc <= {1'b0, rx_p1[1:0]};", 3),
    ('RAW: prohozene poloviny', 'app_v3.v', "it_src = g_cur[0] ? raw_q[47:24] : raw_q[23:0];", "it_src = g_cur[0] ? raw_q[23:0] : raw_q[47:24];", 0),
    # 2026-10-24 (optimalizace casovani): nove struktury -- kazda musi test shodit
    ('1PPS: wnz se pri hrane nenuluje', 'v3_core.v', "win <= 5'd0; wnz <= 1'b0; wnz_b <= 1'b0;\n", "win <= 5'd0; wnz_b <= 1'b0;\n", 0),
    ('1PPS: kopie povoleni bez wnz_b', 'v3_core.v', "    wire       pub_b = pend_b & wnz_b & (fok_b | wok_b);",
     "    wire       pub_b = pend_b & (fok_b | wok_b);", 0),
    ('tabulka B: kopie adresy se neaktualizuje', 'v3_core.v', "lw_a_qa <= lwa_s1; lw_a_qb <= lwa_s1;", "lw_a_qa <= lwa_s1;", 2),
    ('FIFO: fnz po vyberu vzdy 1', 'v3_core.v', "fnz <= fn[1]; end", "fnz <= 1'b1; end", 0),
    ('soucty: kopie first_b se nenuluje', 'v3_core.v', "first <= 1'b1; first_b <= 1'b1;", "first <= 1'b1;", 0),
    ('nfc: v taktu clear 1', 'v3_core.v', "                nfc_a   <= 1'b0; nfc_b <= 1'b0;\n", "                nfc_a   <= 1'b1; nfc_b <= 1'b1;\n", 0),
    ('nfc: pri seg_tick nenulovan', 'v3_core.v', "            nfc_a  <= 1'b0; nfc_b <= 1'b0;\n", "", 0),
    # 2026-10-25 (kruh v 16 SDPB): drive kopie pro horni pulslovo neposouvala; ted bajty 2, 3 slova ctou bajty 0, 1
    ('ring: horni pulslovo bez rotace', 'v3_core.v', "raddr[RAW+4:6], raddr[1:0], 3'b000};", "raddr[RAW+4:6], 1'b0, raddr[0], 3'b000};", 0),
    # 2026-10-25 (kruh v 16 SDPB): nove struktury -- slovo 0 B (FLAGS, zive) ve stejnem taktu jako A; konec zapisu o takt driv
    ('ring: slovo 0 B v taktu A', 'v3_core.v', "            wsB0 <= (kc == DRAIN + 7);", "            wsB0 <= (kc == DRAIN - 1);", 0),
    ('ring: konec zapisu o takt driv', 'v3_core.v', "            kend <= (kc == DRAIN + 17);", "            kend <= (kc == DRAIN + 16);", 0),
    ('soucty: x0 se v clear nenuluje', 'v3_core.v', "            x0    <= 40'd0; t0 <= 48'd0;", "            t0 <= 48'd0;", 0),
    # 2026-10-25 (ts_hq bez vyberu): v tv_z se pri amt = 1 neprepise (horni cast o takt starsi), resp. nenacte v tv_y, resp.
    # prepise i pri amt = 2. amt = 1 (polozka s x14 = 0) testy topv3* nevyvolaji -> rezim 10 (tb_tdc3_eq)
    ('znacka: ts_hq pri amt 1 bez prepisu', 'v3_core.v', "            if (tv_y | (tv_z & ~lut_q3[15])) ts_hq <= tr1;", "            if (tv_y) ts_hq <= tr1;", 10),
    ('znacka: ts_hq prepis i pri amt 2', 'v3_core.v', "            if (tv_y | (tv_z & ~lut_q3[15])) ts_hq <= tr1;", "            if (tv_y | tv_z) ts_hq <= tr1;", 10),
    ('znacka: ts_hq bez nacteni v tv_y', 'v3_core.v', "            if (tv_y | (tv_z & ~lut_q3[15])) ts_hq <= tr1;", "            if (tv_z & ~lut_q3[15]) ts_hq <= tr1;", 0),
    # 2026-10-25 (N v DSP): pricita jen znacky za prvni (v1 misto tk1), bez nulovani v clear
    ('N v DSP: bez prvni znacky', 'v3_core.v', "            else if (tk1) n_d <= n_d + 24'd1;", "            else if (v1) n_d <= n_d + 24'd1;", 0),
    ('N v DSP: bez clear', 'v3_core.v', "            if (clr_d)    n_d <= 24'd0;\n            else if (tk1)", "            if (tk1)", 9),
    # 2026-10-25 (casovani o_ovl): priznak CS bez zpozdeneho cs_act (cs z taktu po take), priznak bubliny pri kazde znacce
    ('o_ovl: cs o takt pozdeji', 'v3_core.v', "        if (tk1 & cs_f)  o_ovl <= 4'd1;", "        if (tk1 & cs_act) o_ovl <= 4'd1;", 9),
    ('o_bub: bez bub', 'v3_core.v', "        if (tk1 & bub_f) o_bub <= 8'd1;", "        if (tk1) o_bub <= 8'd1;", 9),
    ('ring: slovo 0 B v taktu A (holdinv)', 'v3_core.v', "            wsB0 <= (kc == DRAIN + 7);", "            wsB0 <= (kc == DRAIN - 1);", 7),
    ('hold_s: hx bez boot_tc', 'top_v3.v', "    wire bd_nx  = ok_s[1] & (boot_done | boot_tc);", "    wire bd_nx  = ok_s[1] & boot_done;", 7),
    ('hold_s: hx bez ok_s', 'top_v3.v', "    wire bd_nx  = ok_s[1] & (boot_done | boot_tc);", "    wire bd_nx  = boot_done | boot_tc;", 7),
    # 2026-10-31 (FW 0x0509, STATUS #347 krok 1): kalibrace TDC ze vstupniho pinu (rezim 11 = topv3pin)
    ('pin: retez pri sberu vzdy z RO', 'v3_core.v', "    wire sig_eff = (s_col & ~cal_pin) ? ro : sig_raw;", "    wire sig_eff = s_col ? ro : sig_raw;", 12),
    ('pin: retez pri sberu vzdy z pinu', 'v3_core.v', "    wire sig_eff = (s_col & ~cal_pin) ? ro : sig_raw;", "    wire sig_eff = sig_raw;", 12),
    ('pin: ring oscilator bezi i pri pinu', 'top_v3.v', "    ring_osc u_ro (.en((use_ro_a & ~pin_a) | (use_ro_b & ~pin_b)), .out(ro_sig));",
     "    ring_osc u_ro (.en(use_ro_a | use_ro_b), .out(ro_sig));", 13),
    ('pin: zdroj B se nenastavi', 'top_v3.v', "            if (cmd_b) pin_b <= cp2;", "", 13),
    ('pin: povel bez bitu 3 nevraci RO', 'top_v3.v', "            if (cmd_b) pin_b <= cp2;", "            if (cmd_b & cp2) pin_b <= 1'b1;", 13),
    ('pin: bajt 51 bez zdroje', 'app_v3.v', "            8'd51: hb = {4'd0, st_cal_src, st_cal_wait};", "            8'd51: hb = {6'd0, st_cal_wait};", 13),
]
RTL = ['top_v3.v', 'v3_core.v', 'app_v3.v', 'spi_slave_phy_v3.v', 'spi_app.v', 'tdc.v']
# 2026-10-24: EKVIVALENTNI mutanty (test je shodit nemuze; nezachyceni se nepocita jako chyba, vypise se zduvodneni)
EKV = {
    # pfl_p = pps_gt1 ? pps_pfl_p : 0. Pri seq = 1 je pps_pfl_p = pfl_l pred prvni hranou = 0 (pps_cap3 nema reset,
    # pfl_l zacina 0), takze hradlo seq_gt1 nema pozorovatelny ucinek; stopa topv3 s touto mutaci je shodna s base/
    # 2026-10-25: od FW 0x0507 (predchozi 1PPS v hlavicce zrusen) nema seq_gt1 / pps_gt1 zadneho spotrebitele (app_v3 vstup
    # pps_gt1 nepouziva) -> mutace je ekvivalentni uz v base/ (drivejsi zduvodneni s hradlem pfl_p plati pro FW 0x0506)
    '1PPS: seq > 1 vzdy': 'seq_gt1 (pps_gt1) nema od FW 0x0507 spotrebitele (pfl_p z hlavicky zrusen)',
    # FW 0x0506: spotrebitel (seg_chan3) bere znacku az s tvd = ts_valid o takt pozdeji. ts_valid o takt driv dava tvd
    # v taktu, kdy ts_ps uz nese novou znacku (drzi se >= 5 taktu) a hlava FIFO je tyz index -> stejne hodnoty.
    # O 2 takty driv (tv_y) uz cte predchozi znacku -> mutace 'znacka: ts_valid o 2 takty driv' (rezim 8).
    'znacka: ts_valid o takt driv': 'tvd (ts_valid o takt pozdeji) cte ts_ps uz s novou znackou -> stejne hodnoty',
}


def pairs(m):
    """[(kotva, nahrada), ...] -- jedna dvojice, nebo seznam dvojic v miste kotvy (b = None)."""
    name, fn, a, b, mode = m
    return a if isinstance(a, list) else [(a, b)]


def check_anchors(sel):
    bad = []
    for m in sel:
        s = open(os.path.join(src, m[1]), encoding='utf-8').read()
        for a, _ in pairs(m):
            if s.count(a) != 1:
                bad.append('%-40s %s: kotva %dx: %r' % (m[0], m[1], s.count(a), a[:70]))
    return bad


def run(m):
    name, fn, a, b, mode = m
    d = os.path.join(out, re.sub(r'[^A-Za-z0-9_.-]', '', name.replace(' ', '_')))   # Windows: bez > : ,
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    for f in RTL:
        shutil.copy(os.path.join(src, f), d)
    p = os.path.join(d, fn)
    s = open(p, encoding='utf-8').read()
    for aa, bb in pairs(m):
        if s.count(aa) != 1:
            return name, 'KOTVA NENALEZENA (%dx)' % s.count(aa), '', 0
        s = s.replace(aa, bb)
    open(p, 'w', encoding='utf-8').write(s)
    vvp = os.path.join(d, 't.vvp')
    top, tbf = TBS.get(mode, ('tb_top_v3', 'tb_top_v3.sv'))
    cmd = ['iverilog', '-g2012', '-I', sim] + TDC + MODE[mode] + ['-s', top, '-o', vvp,
           os.path.join(sim, 'gowin_models.v'), os.path.join(sim, 'gowin_models_ext.v')] + [os.path.join(d, f) for f in RTL] + [os.path.join(sim, tbf)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        return name, 'PREKLAD SELHAL', (r.stdout + r.stderr)[:200], 0
    t0 = time.time()
    try:
        r = subprocess.run(['vvp', '-n', vvp], capture_output=True, text=True, cwd=d, timeout=4 * 3600)
    except subprocess.TimeoutExpired:
        return name, 'CASOVY LIMIT', '', time.time() - t0
    caught = 'PASS' not in r.stdout
    if not caught and name in EKV:
        return name, 'EKVIVALENTNI', EKV[name][:80], time.time() - t0
    first = next((l.strip() for l in r.stdout.splitlines() if 'CHYBA' in l or 'FAIL' in l), '')
    return name, 'ZACHYCENO' if caught else '!!! NEZACHYCENO', first[:80], time.time() - t0


sel = [m for m in M if not only or m[0] in only]
nb = check_anchors(sel)
if nb or selftest:
    print('\n'.join(nb) if nb else 'kotvy OK: %d mutaci, kazda kotva v kodu prave jednou' % len(sel))
    sys.exit(1 if nb else 0)
bad = 0
with ThreadPoolExecutor(max_workers=jobs) as ex:
    for name, res, first, dt in ex.map(run, sel):
        print('%-34s %-16s %4.0f s  %s' % (name, res, dt, first), flush=True)
        bad += 0 if res in ('ZACHYCENO', 'EKVIVALENTNI') else 1
print('\nvsechny mutace zachyceny' if bad == 0 else '\n%d mutaci NEZACHYCENO' % bad)
sys.exit(1 if bad else 0)
