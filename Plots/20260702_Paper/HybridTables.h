// Parser for the HYBRID model prediction tables in NUMERICAL_TABLES.md.
// Tables are keyed by (ZPT range, trkPT range, observable) and carry six sample
// columns: pp, pPb nPDF-only, pPb WO/MO, WO/MOn, WOn/MO, WOn/MOn.
// Values are 1/N_Z dN/dX after mixed-event subtraction, PAS folding, and the
// final 0.5 scale — the same normalization as the plotted data histograms.

#ifndef HYBRIDTABLES_H
#define HYBRIDTABLES_H

#include <TH1D.h>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

class HybridTables {
public:
    struct Row {
        double v[6];
        double e[6];
    };

    // column name -> table column index
    static int ColumnIndex(const std::string &name) {
        if (name == "pp")      return 0;
        if (name == "nPDF")    return 1;
        if (name == "WO_MO")   return 2;
        if (name == "WO_MOn")  return 3;
        if (name == "WOn_MO")  return 4;
        if (name == "WOn_MOn") return 5;
        return -1;
    }

    // column name -> human-readable legend qualifier
    static std::string ColumnLabel(const std::string &name) {
        if (name == "pp")      return "pp";
        if (name == "nPDF")    return "nPDF only";
        if (name == "WO_MO")   return "wake off, Moliere off";
        if (name == "WO_MOn")  return "wake off, Moliere on";
        if (name == "WOn_MO")  return "wake on, Moliere off";
        if (name == "WOn_MOn") return "wake on, Moliere on";
        return name;
    }

    // Band-magnitude histogram for BuildSystematicBand: bin contents are the
    // uncertainties of the input histogram.
    static TH1D *ErrorsToBand(const TH1D *h, const char *name) {
        if (h == nullptr)
            return nullptr;
        TH1D *band = (TH1D*)h->Clone(name);
        band->SetDirectory(nullptr);
        for (int i = 1; i <= band->GetNbinsX(); ++i) {
            band->SetBinContent(i, h->GetBinError(i));
            band->SetBinError(i, 0);
        }
        return band;
    }

    bool Load(const std::string &path) {
        std::ifstream in(path.c_str());
        if (!in.is_open())
            return false;

        std::string line;
        std::string zPt, trkPt, obs;
        while (std::getline(in, line)) {
            if (line.rfind("## ", 0) == 0 && line.rfind("####", 0) != 0
                && line.rfind("###", 0) != 0) {
                // ZPT section header, e.g. "## 0 < $p_T^Z$ < 500 GeV"
                zPt.clear(); trkPt.clear(); obs.clear();
                if (line.find("p_T^Z") != std::string::npos) {
                    std::vector<std::string> nums = NumberTokens(line);
                    if (nums.size() >= 2)
                        zPt = nums[0] + "_" + nums[1];
                }
            } else if (line.rfind("#### ", 0) == 0) {
                // observable + trkPT header, e.g.
                // "#### $\Delta\varphi_{\mathrm{ch},Z}$, 0.5 < $p_T^{\mathrm{ch}}$ < 2 GeV"
                trkPt.clear(); obs.clear();
                if (zPt.empty())
                    continue;
                if (line.find("\\Delta\\varphi") != std::string::npos)
                    obs = "phi";
                else if (line.find("\\Delta y") != std::string::npos)
                    obs = "eta";
                else
                    continue;
                std::vector<std::string> nums = NumberTokens(line);
                if (nums.size() >= 2)
                    trkPt = nums[nums.size()-2] + "_" + nums[nums.size()-1];
                else
                    obs.clear();
            } else if (line.rfind("| [", 0) == 0) {
                if (zPt.empty() || trkPt.empty() || obs.empty())
                    continue;
                std::vector<std::string> cells = SplitCells(line);
                if (cells.size() < 8)
                    continue;   // need bin label + 6 sample columns
                Row row;
                bool good = true;
                for (int c = 0; c < 6; ++c) {
                    std::istringstream iss(cells[2 + c]);
                    std::string pm;
                    if (!(iss >> row.v[c] >> pm >> row.e[c])) { good = false; break; }
                }
                if (good)
                    Tables[Key(zPt, trkPt, obs)].push_back(row);
            }
        }
        SynthesizeInclusiveTrkPt();
        return !Tables.empty();
    }

    bool Has(const std::string &zPt, const std::string &trkPt, bool eta) const {
        auto it = Tables.find(Key(zPt, trkPt, eta ? "eta" : "phi"));
        if (it == Tables.end())
            return false;
        return (int)it->second.size() == (eta ? 12 : 6);
    }

    // Build a 12-bin histogram matching the result-plot axes.
    // DeltaEta: 12 bins on [-3.87, 3.87], filled directly (already symmetric).
    // DeltaPhi: 12 bins on [-pi/2, 3pi/2]; the six folded [0, pi] table rows fill
    // bins 4..9 and are mirrored into bins 3..1 (near side) and 12..10 (away side),
    // consistent with the Symmetrize1DPhi convention.
    TH1D *MakeHist(const std::string &zPt, const std::string &trkPt, bool eta,
        const std::string &column, const char *name) const {
        int col = ColumnIndex(column);
        if (col < 0 || !Has(zPt, trkPt, eta))
            return nullptr;
        const std::vector<Row> &rows = Tables.at(Key(zPt, trkPt, eta ? "eta" : "phi"));

        TH1D *h = nullptr;
        if (eta) {
            h = new TH1D(name, "", 12, -3.87, 3.87);
            for (int i = 0; i < 12; ++i) {
                h->SetBinContent(i + 1, rows[i].v[col]);
                h->SetBinError(i + 1, rows[i].e[col]);
            }
        } else {
            h = new TH1D(name, "", 12, -M_PI/2, 3*M_PI/2);
            for (int i = 0; i < 6; ++i) {
                h->SetBinContent(4 + i, rows[i].v[col]);
                h->SetBinError(4 + i, rows[i].e[col]);
            }
            int nearMirror[3] = {3, 2, 1};      // rows 0..2 -> bins 3, 2, 1
            int awayMirror[3] = {12, 11, 10};   // rows 3..5 -> bins 12, 11, 10
            for (int i = 0; i < 3; ++i) {
                h->SetBinContent(nearMirror[i], rows[i].v[col]);
                h->SetBinError(nearMirror[i], rows[i].e[col]);
                h->SetBinContent(awayMirror[i], rows[3 + i].v[col]);
                h->SetBinError(awayMirror[i], rows[3 + i].e[col]);
            }
        }
        h->SetDirectory(nullptr);
        return h;
    }

    // pPb(column) - pp, the self-consistent model difference for lower panels.
    TH1D *MakeDiffHist(const std::string &zPt, const std::string &trkPt, bool eta,
        const std::string &column, const char *name) const {
        TH1D *hPPb = MakeHist(zPt, trkPt, eta, column, name);
        if (hPPb == nullptr)
            return nullptr;
        TH1D *hPP = MakeHist(zPt, trkPt, eta, "pp", Form("%s_ppref", name));
        if (hPP == nullptr) { delete hPPb; return nullptr; }
        hPPb->Add(hPP, -1);
        delete hPP;
        return hPPb;
    }

private:
    std::map<std::string, std::vector<Row>> Tables;

    static std::string Key(const std::string &zPt, const std::string &trkPt,
        const std::string &obs) {
        return zPt + "|" + trkPt + "|" + obs;
    }

    // The tables carry only the three scan track-pT bins, which tile the
    // inclusive 0.5-15 GeV selection exactly. Since every column is a per-Z
    // track yield with a common N_Z normalization, the inclusive bin is the
    // bin-by-bin sum of the three sub-bins (errors in quadrature).
    void SynthesizeInclusiveTrkPt() {
        const char *subBins[3] = {"0.5_2", "2_4", "4_15"};
        std::vector<std::string> zPts;
        for (const auto &kv : Tables) {
            std::string zPt = kv.first.substr(0, kv.first.find('|'));
            bool seen = false;
            for (const std::string &z : zPts)
                if (z == zPt) { seen = true; break; }
            if (!seen)
                zPts.push_back(zPt);
        }
        for (const std::string &zPt : zPts) {
            for (const std::string &obs : {std::string("phi"), std::string("eta")}) {
                if (Tables.count(Key(zPt, "0.5_15", obs)))
                    continue;
                const std::vector<Row> *sub[3];
                bool complete = true;
                for (int b = 0; b < 3; ++b) {
                    auto it = Tables.find(Key(zPt, subBins[b], obs));
                    if (it == Tables.end()) { complete = false; break; }
                    sub[b] = &it->second;
                }
                if (!complete || sub[0]->size() != sub[1]->size()
                    || sub[0]->size() != sub[2]->size())
                    continue;
                std::vector<Row> summed(sub[0]->size());
                for (size_t i = 0; i < summed.size(); ++i) {
                    for (int c = 0; c < 6; ++c) {
                        double v = 0, e2 = 0;
                        for (int b = 0; b < 3; ++b) {
                            v += (*sub[b])[i].v[c];
                            e2 += (*sub[b])[i].e[c] * (*sub[b])[i].e[c];
                        }
                        summed[i].v[c] = v;
                        summed[i].e[c] = std::sqrt(e2);
                    }
                }
                Tables[Key(zPt, "0.5_15", obs)] = summed;
            }
        }
    }

    // standalone numeric tokens ([0-9.] runs containing at least one digit)
    static std::vector<std::string> NumberTokens(const std::string &s) {
        std::vector<std::string> out;
        std::string cur;
        for (char c : s) {
            if ((c >= '0' && c <= '9') || c == '.') {
                cur += c;
            } else {
                if (cur.find_first_of("0123456789") != std::string::npos)
                    out.push_back(cur);
                cur.clear();
            }
        }
        if (cur.find_first_of("0123456789") != std::string::npos)
            out.push_back(cur);
        return out;
    }

    static std::vector<std::string> SplitCells(const std::string &line) {
        std::vector<std::string> cells;
        std::string cur;
        for (char c : line) {
            if (c == '|') { cells.push_back(cur); cur.clear(); }
            else cur += c;
        }
        cells.push_back(cur);
        return cells;
    }
};

#endif
