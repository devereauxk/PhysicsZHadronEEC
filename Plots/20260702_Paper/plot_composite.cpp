#include <TFile.h>
#include <TH1D.h>
#include <TH2D.h>
#include <TTree.h>
#include <TCanvas.h>
#include <TPad.h>
#include <TLegend.h>
#include <TLatex.h>
#include <TLine.h>
#include <TGraph.h>
#include <TGraphErrors.h>
#include <TGraphAsymmErrors.h>
#include <TSystem.h>
#include <THLimitsFinder.h>
#include <iostream>
#include <vector>
#include <string>
#include <cmath>

using namespace std;

#include "KylesPlotting.h"
#include "CommandLine.h"
#include "HybridTables.h"

// ── Utility functions (same as plot_central_combined.cpp) ──────────────

struct ResultProjectionWindow {
    int DeltaPhiXFirst = 0, DeltaPhiXLast = 0;
    int DeltaEtaYFirst = 1, DeltaEtaYLast = 1;
};
void SetModified12x12ProjectionWindow(ResultProjectionWindow &w) {
    w.DeltaPhiXFirst = 7; w.DeltaPhiXLast = 12;
    w.DeltaEtaYFirst = 4; w.DeltaEtaYLast = 6;
}

void Symmetrize2DFourfold(TH2D *h) {
    if (!h || h->GetNbinsX() != 12 || h->GetNbinsY() != 12) return;
    TH2D *c = (TH2D*)h->Clone("_s2d"); c->SetDirectory(nullptr);
    for (int i = 1; i <= 12; ++i) {
        int mi = 13 - i;
        for (int j = 1; j <= 12; ++j) {
            int mj = (j <= 6) ? (7 - j) : (19 - j);
            h->SetBinContent(i, j, 0.25*(c->GetBinContent(i,j)+c->GetBinContent(mi,j)
                +c->GetBinContent(i,mj)+c->GetBinContent(mi,mj)));
            h->SetBinError(i, j, 0.25*sqrt(pow(c->GetBinError(i,j),2)+pow(c->GetBinError(mi,j),2)
                +pow(c->GetBinError(i,mj),2)+pow(c->GetBinError(mi,mj),2)));
        }
    }
    delete c;
}
void Symmetrize1DEta(TH1D *h) {
    if (!h) return;
    int n = h->GetNbinsX();
    for (int i = 0; i < n/2; ++i) {
        int mi = n-1-i;
        double v = 0.5*(h->GetBinContent(i+1)+h->GetBinContent(mi+1));
        double e = 0.5*sqrt(pow(h->GetBinError(i+1),2)+pow(h->GetBinError(mi+1),2));
        h->SetBinContent(i+1, v); h->SetBinError(i+1, e);
        h->SetBinContent(mi+1, v); h->SetBinError(mi+1, e);
    }
}
void Symmetrize1DPhi(TH1D *h) {
    if (!h || h->GetNbinsX() != 12) return;
    for (int j = 0; j < 3; ++j) {
        int mj = 5-j;
        double v = 0.5*(h->GetBinContent(j+1)+h->GetBinContent(mj+1));
        double e = 0.5*sqrt(pow(h->GetBinError(j+1),2)+pow(h->GetBinError(mj+1),2));
        h->SetBinContent(j+1, v); h->SetBinError(j+1, e);
        h->SetBinContent(mj+1, v); h->SetBinError(mj+1, e);
    }
    for (int j = 6; j < 9; ++j) {
        int mj = 17-j;
        double v = 0.5*(h->GetBinContent(j+1)+h->GetBinContent(mj+1));
        double e = 0.5*sqrt(pow(h->GetBinError(j+1),2)+pow(h->GetBinError(mj+1),2));
        h->SetBinContent(j+1, v); h->SetBinError(j+1, e);
        h->SetBinContent(mj+1, v); h->SetBinError(mj+1, e);
    }
}

TH1D *LoadSystHist(const string &fn, const string &hn, const string &cn) {
    TFile f(fn.c_str(), "READ");
    if (f.IsZombie()) return nullptr;
    TH1D *h = (TH1D*)f.Get(hn.c_str());
    if (!h) return nullptr;
    h = (TH1D*)h->Clone(cn.c_str());
    h->SetDirectory(nullptr);
    return h;
}

struct JKContrib {
    double SignalNZ = 0, MixNZ = 0;
    vector<float> SignalEta, MixEta, SignalPhi, MixPhi;
};

void AppendJK(TFile *f, const string &tree, vector<JKContrib> &out) {
    if (!f) return;
    TTree *t = (TTree*)f->Get(tree.c_str());
    if (!t) return;
    double sNZ = 0, mNZ = 0;
    vector<float> *sE = nullptr, *mE = nullptr, *sP = nullptr, *mP = nullptr;
    t->SetBranchAddress("SignalNZ", &sNZ); t->SetBranchAddress("MixNZ", &mNZ);
    t->SetBranchAddress("SignalEta", &sE); t->SetBranchAddress("MixEta", &mE);
    t->SetBranchAddress("SignalPhi", &sP); t->SetBranchAddress("MixPhi", &mP);
    for (Long64_t i = 0; i < t->GetEntries(); ++i) {
        t->GetEntry(i);
        out.push_back({sNZ, mNZ, *sE, *mE, *sP, *mP});
    }
}

vector<double> ComputeJKSigma(const vector<JKContrib> &ev, const TH1D *h, bool useEta) {
    int nb = h->GetNbinsX();
    vector<double> sigma(nb, 0);
    if (ev.size() < 2) return sigma;
    double tSNZ = 0, tMNZ = 0;
    vector<double> fS(nb, 0), fM(nb, 0);
    for (auto &e : ev) {
        tSNZ += e.SignalNZ; tMNZ += e.MixNZ;
        for (int i = 0; i < nb; ++i) {
            fS[i] += (useEta ? e.SignalEta[i] : e.SignalPhi[i]);
            fM[i] += (useEta ? e.MixEta[i] : e.MixPhi[i]);
        }
    }
    int valid = 0;
    for (auto &e : ev)
        if (tSNZ - e.SignalNZ > 0 && tMNZ - e.MixNZ > 0) valid++;
    if (valid < 2) return sigma;
    for (int i = 0; i < nb; ++i) {
        double full = fS[i]/tSNZ - fM[i]/tMNZ;
        double var = 0;
        for (auto &e : ev) {
            if (tSNZ - e.SignalNZ <= 0 || tMNZ - e.MixNZ <= 0) continue;
            double sv = (fS[i] - (useEta ? e.SignalEta[i] : e.SignalPhi[i])) / (tSNZ - e.SignalNZ);
            double mv = (fM[i] - (useEta ? e.MixEta[i] : e.MixPhi[i])) / (tMNZ - e.MixNZ);
            double d = sv - mv - full;
            var += d*d;
        }
        sigma[i] = sqrt((valid-1.0)/valid * var);
    }
    return sigma;
}

void ApplyJKErrors(TH1D *hEta, TH1D *hPhi, const vector<JKContrib> &ev) {
    if (ev.size() < 2) return;
    auto sE = ComputeJKSigma(ev, hEta, true);
    auto sP = ComputeJKSigma(ev, hPhi, false);
    for (int i = 1; i <= hEta->GetNbinsX(); ++i) hEta->SetBinError(i, sE[i-1]);
    for (int i = 1; i <= hPhi->GetNbinsX(); ++i) hPhi->SetBinError(i, sP[i-1]);
}

void ApplyCombinedJKErrors(TH1D *hEta, TH1D *hPhi,
    const vector<JKContrib> &evPPb, const vector<JKContrib> &evPbP,
    double NZ_pPb, double NZ_PbP) {
    double tot = NZ_pPb + NZ_PbP;
    double w1 = NZ_pPb/tot, w2 = NZ_PbP/tot;
    auto eE1 = ComputeJKSigma(evPPb, hEta, true);
    auto eP1 = ComputeJKSigma(evPPb, hPhi, false);
    auto eE2 = ComputeJKSigma(evPbP, hEta, true);
    auto eP2 = ComputeJKSigma(evPbP, hPhi, false);
    for (int i = 1; i <= hEta->GetNbinsX(); ++i)
        hEta->SetBinError(i, sqrt(w1*w1*eE1[i-1]*eE1[i-1] + w2*w2*eE2[i-1]*eE2[i-1]));
    for (int i = 1; i <= hPhi->GetNbinsX(); ++i)
        hPhi->SetBinError(i, sqrt(w1*w1*eP1[i-1]*eP1[i-1] + w2*w2*eP2[i-1]*eP2[i-1]));
}

// ── Data loading per track-pT bin ──────────────────────────────────────

struct PanelData {
    TH1D *hPhi_pp = nullptr, *hPhi_pPb = nullptr;
    TH1D *hEta_pp = nullptr, *hEta_pPb = nullptr;
    TH1D *hPhi_ppMC = nullptr, *hPhi_pPbMC = nullptr;
    TH1D *hEta_ppMC = nullptr, *hEta_pPbMC = nullptr;
    TH1D *hPhi_pPbMCDiff = nullptr, *hEta_pPbMCDiff = nullptr;
    vector<TH1D*> hPhi_hybrid, hEta_hybrid;
    vector<TH1D*> hPhi_hybridDiff, hEta_hybridDiff;
    TH1D *topSystPhi_pp = nullptr, *topSystPhi_pPb = nullptr;
    TH1D *topSystEta_pp = nullptr, *topSystEta_pPb = nullptr;
    TH1D *diffSystPhi = nullptr, *diffSystEta = nullptr;
    string trkLabel;
};

PanelData LoadPanel(const string &trkPt, const string &zPt,
    const string &baseDir, const string &systDir,
    const string &ppTag, const string &pPbTag,
    const string &ppSystTag, const string &pPbSystTag,
    const string &ppMCPrefix = "", const string &ppMCTag = "",
    const string &pPbMCTag = "") {

    PanelData pd;
    size_t p = trkPt.find('_');
    string lo = trkPt.substr(0, p), hi = trkPt.substr(p+1);
    pd.trkLabel = Form("%s < p_{T}^{ch} < %s GeV", lo.c_str(), hi.c_str());

    // pp
    string ppFile = Form("%s/pp_trkResidual_%s_ZPT%s", baseDir.c_str(), ppTag.c_str(), zPt.c_str());
    TFile *fpp = TFile::Open(Form("%s-result.root", ppFile.c_str()), "READ");
    if (!fpp || fpp->IsZombie()) { cerr << "Cannot open pp " << ppFile << endl; return pd; }

    TH1D *phiPP = (TH1D*)fpp->Get(Form("DeltaPhi_Result%s", trkPt.c_str()));
    TH1D *etaPP = (TH1D*)fpp->Get(Form("DeltaEta_Result%s", trkPt.c_str()));
    if (!phiPP || !etaPP) { cerr << "Missing pp hists for " << trkPt << endl; return pd; }
    phiPP = (TH1D*)phiPP->Clone(Form("pp_phi_%s", trkPt.c_str())); phiPP->SetDirectory(nullptr);
    etaPP = (TH1D*)etaPP->Clone(Form("pp_eta_%s", trkPt.c_str())); etaPP->SetDirectory(nullptr);

    vector<JKContrib> jkPP;
    AppendJK(fpp, Form("JackknifeProjection%s", trkPt.c_str()), jkPP);
    if (jkPP.size() >= 2) {
        ApplyJKErrors(etaPP, phiPP, jkPP);
        for (int i = 1; i <= etaPP->GetNbinsX(); ++i) etaPP->SetBinError(i, etaPP->GetBinError(i)/etaPP->GetBinWidth(i));
        for (int i = 1; i <= phiPP->GetNbinsX(); ++i) phiPP->SetBinError(i, phiPP->GetBinError(i)/phiPP->GetBinWidth(i));
    }
    phiPP->Scale(0.5); etaPP->Scale(0.5);
    if (etaPP->GetNbinsX() == 12) { Symmetrize1DEta(etaPP); Symmetrize1DPhi(phiPP); }

    // pPb + PbP combine
    string pPbFile = Form("%s/pPb_trkResidual_%s_ZPT%s", baseDir.c_str(), pPbTag.c_str(), zPt.c_str());
    string PbPFile = Form("%s/PbP_trkResidual_%s_ZPT%s", baseDir.c_str(), pPbTag.c_str(), zPt.c_str());

    TFile *fpPb = TFile::Open(Form("%s-nosub.root", pPbFile.c_str()), "READ");
    TFile *fPbP = TFile::Open(Form("%s-nosub.root", PbPFile.c_str()), "READ");
    if (!fpPb || fpPb->IsZombie() || !fPbP || fPbP->IsZombie()) {
        cerr << "Cannot open pPb/PbP nosub for " << trkPt << endl; return pd;
    }

    auto load2D = [&](TFile *f, const string &prefix) {
        TH2D *hD = (TH2D*)((TH2D*)f->Get(Form("hData_%s", trkPt.c_str())))->Clone(Form("%s_D_%s", prefix.c_str(), trkPt.c_str()));
        TH2D *hM = (TH2D*)((TH2D*)f->Get(Form("hMixData_%s", trkPt.c_str())))->Clone(Form("%s_M_%s", prefix.c_str(), trkPt.c_str()));
        TH1D *nD = (TH1D*)((TH1D*)f->Get(Form("hNZData_%s", trkPt.c_str())))->Clone(Form("%s_nD_%s", prefix.c_str(), trkPt.c_str()));
        TH1D *nM = (TH1D*)((TH1D*)f->Get(Form("hNZMixData_%s", trkPt.c_str())))->Clone(Form("%s_nM_%s", prefix.c_str(), trkPt.c_str()));
        hD->SetDirectory(nullptr); hM->SetDirectory(nullptr);
        nD->SetDirectory(nullptr); nM->SetDirectory(nullptr);
        hD->Scale(nD->GetBinContent(1));
        hM->Scale(nM->GetBinContent(1));
        return make_tuple(hD, hM, nD, nM);
    };

    auto [dPPb, mPPb, nPPb, nmPPb] = load2D(fpPb, "pPb");
    auto [dPbP, mPbP, nPbP, nmPbP] = load2D(fPbP, "PbP");

    vector<JKContrib> jkPPb, jkPbP;
    AppendJK(fpPb, Form("JackknifeProjection%s", trkPt.c_str()), jkPPb);
    AppendJK(fPbP, Form("JackknifeProjection%s", trkPt.c_str()), jkPbP);

    TH2D *S = (TH2D*)dPPb->Clone(Form("S_%s", trkPt.c_str())); S->Add(dPbP);
    double SNZ = nPPb->GetBinContent(1) + nPbP->GetBinContent(1);
    S->Scale(1.0/SNZ);
    TH2D *B = (TH2D*)mPPb->Clone(Form("B_%s", trkPt.c_str())); B->Add(mPbP);
    double BNZ = nmPPb->GetBinContent(1) + nmPbP->GetBinContent(1);
    B->Scale(1.0/BNZ);
    S->Add(B, -1);
    Symmetrize2DFourfold(S);

    ResultProjectionWindow pw;
    SetModified12x12ProjectionWindow(pw);
    TH1D *projPhi = (TH1D*)S->ProjectionY(Form("projPhi_%s", trkPt.c_str()), pw.DeltaPhiXFirst, pw.DeltaPhiXLast);
    TH1D *projEta = (TH1D*)S->ProjectionX(Form("projEta_%s", trkPt.c_str()), pw.DeltaEtaYFirst, pw.DeltaEtaYLast);
    divideByWidth(projPhi); projPhi->Scale(0.5);
    divideByWidth(projEta); projEta->Scale(0.5);
    Symmetrize1DPhi(projPhi); Symmetrize1DEta(projEta);

    ApplyCombinedJKErrors(projEta, projPhi, jkPPb, jkPbP,
        nPPb->GetBinContent(1), nPbP->GetBinContent(1));

    pd.hPhi_pp = phiPP; pd.hPhi_pPb = projPhi;
    pd.hEta_pp = etaPP; pd.hEta_pPb = projEta;

    // Systematics
    string ppSystFile = Form("%s/pp_%s_ZPT%s_trkPT%s-systematics.root",
        systDir.c_str(), ppSystTag.c_str(), zPt.c_str(), trkPt.c_str());
    string pPbSystFile = Form("%s/pPbPbp_%s_ZPT%s_trkPT%s-systematics.root",
        systDir.c_str(), pPbSystTag.c_str(), zPt.c_str(), trkPt.c_str());

    pd.topSystPhi_pp = LoadSystHist(ppSystFile, "Total_DeltaPhi", Form("sPhi_pp_%s", trkPt.c_str()));
    pd.topSystEta_pp = LoadSystHist(ppSystFile, "Total_DeltaEta", Form("sEta_pp_%s", trkPt.c_str()));
    pd.topSystPhi_pPb = LoadSystHist(pPbSystFile, "Total_DeltaPhi", Form("sPhi_pPb_%s", trkPt.c_str()));
    pd.topSystEta_pPb = LoadSystHist(pPbSystFile, "Total_DeltaEta", Form("sEta_pPb_%s", trkPt.c_str()));
    pd.diffSystPhi = LoadSystHist(pPbSystFile, "DifferenceTotal_DeltaPhi", Form("dsPhi_%s", trkPt.c_str()));
    pd.diffSystEta = LoadSystHist(pPbSystFile, "DifferenceTotal_DeltaEta", Form("dsEta_%s", trkPt.c_str()));

    // pp MC (Pythia8+MadGraph EE-extrapolated)
    if (!ppMCPrefix.empty()) {
        string ppMCFile = Form("%s/%s_%s_ZPT%s-result.root",
            baseDir.c_str(), ppMCPrefix.c_str(), ppMCTag.c_str(), zPt.c_str());
        TFile *fppMC = TFile::Open(ppMCFile.c_str(), "READ");
        if (fppMC && !fppMC->IsZombie()) {
            TH1D *phiMC = (TH1D*)fppMC->Get(Form("DeltaPhi_Result%s", trkPt.c_str()));
            TH1D *etaMC = (TH1D*)fppMC->Get(Form("DeltaEta_Result%s", trkPt.c_str()));
            if (phiMC && etaMC) {
                phiMC = (TH1D*)phiMC->Clone(Form("ppMC_phi_%s_%s", zPt.c_str(), trkPt.c_str()));
                etaMC = (TH1D*)etaMC->Clone(Form("ppMC_eta_%s_%s", zPt.c_str(), trkPt.c_str()));
                phiMC->SetDirectory(nullptr); etaMC->SetDirectory(nullptr);
                phiMC->Scale(0.5); etaMC->Scale(0.5);
                if (etaMC->GetNbinsX() == 12) { Symmetrize1DEta(etaMC); Symmetrize1DPhi(phiMC); }
                pd.hPhi_ppMC = phiMC; pd.hEta_ppMC = etaMC;
            }
        }
    }

    // pPb+PbP MC (Powheg+EPOS combined)
    if (!pPbMCTag.empty()) {
        string pPbMCFile = Form("%s/pPbMC_Gen_nominal_%s_ZPT%s-nosub.root",
            baseDir.c_str(), pPbMCTag.c_str(), zPt.c_str());
        string PbPMCFile = Form("%s/PbPMC_Gen_nominal_%s_ZPT%s-nosub.root",
            baseDir.c_str(), pPbMCTag.c_str(), zPt.c_str());
        TFile *fMCpPb = TFile::Open(pPbMCFile.c_str(), "READ");
        TFile *fMCPbP = TFile::Open(PbPMCFile.c_str(), "READ");
        if (fMCpPb && !fMCpPb->IsZombie() && fMCPbP && !fMCPbP->IsZombie()) {
            auto loadMC2D = [&](TFile *f, const string &pre) {
                TH2D *hD = (TH2D*)((TH2D*)f->Get(Form("hData_%s", trkPt.c_str())))->Clone(Form("%s_mcD_%s_%s", pre.c_str(), zPt.c_str(), trkPt.c_str()));
                TH2D *hM = (TH2D*)((TH2D*)f->Get(Form("hMixData_%s", trkPt.c_str())))->Clone(Form("%s_mcM_%s_%s", pre.c_str(), zPt.c_str(), trkPt.c_str()));
                TH1D *nD = (TH1D*)((TH1D*)f->Get(Form("hNZData_%s", trkPt.c_str())))->Clone(Form("%s_mcnD_%s_%s", pre.c_str(), zPt.c_str(), trkPt.c_str()));
                TH1D *nM = (TH1D*)((TH1D*)f->Get(Form("hNZMixData_%s", trkPt.c_str())))->Clone(Form("%s_mcnM_%s_%s", pre.c_str(), zPt.c_str(), trkPt.c_str()));
                hD->SetDirectory(nullptr); hM->SetDirectory(nullptr);
                nD->SetDirectory(nullptr); nM->SetDirectory(nullptr);
                hD->Scale(nD->GetBinContent(1));
                hM->Scale(nM->GetBinContent(1));
                return make_tuple(hD, hM, nD, nM);
            };
            auto [mcDpPb, mcMpPb, mcNpPb, mcNMpPb] = loadMC2D(fMCpPb, "pPbMC");
            auto [mcDPbP, mcMPbP, mcNPbP, mcNMPbP] = loadMC2D(fMCPbP, "PbPMC");

            TH2D *mcS = (TH2D*)mcDpPb->Clone(Form("mcS_%s_%s", zPt.c_str(), trkPt.c_str()));
            mcS->Add(mcDPbP);
            double mcSNZ = mcNpPb->GetBinContent(1) + mcNPbP->GetBinContent(1);
            mcS->Scale(1.0/mcSNZ);
            TH2D *mcB = (TH2D*)mcMpPb->Clone(Form("mcB_%s_%s", zPt.c_str(), trkPt.c_str()));
            mcB->Add(mcMPbP);
            double mcBNZ = mcNMpPb->GetBinContent(1) + mcNMPbP->GetBinContent(1);
            mcB->Scale(1.0/mcBNZ);
            mcS->Add(mcB, -1);
            Symmetrize2DFourfold(mcS);

            ResultProjectionWindow mcpw;
            SetModified12x12ProjectionWindow(mcpw);
            TH1D *mcProjPhi = (TH1D*)mcS->ProjectionY(Form("mcProjPhi_%s_%s", zPt.c_str(), trkPt.c_str()), mcpw.DeltaPhiXFirst, mcpw.DeltaPhiXLast);
            TH1D *mcProjEta = (TH1D*)mcS->ProjectionX(Form("mcProjEta_%s_%s", zPt.c_str(), trkPt.c_str()), mcpw.DeltaEtaYFirst, mcpw.DeltaEtaYLast);
            divideByWidth(mcProjPhi); mcProjPhi->Scale(0.5);
            divideByWidth(mcProjEta); mcProjEta->Scale(0.5);
            Symmetrize1DPhi(mcProjPhi); Symmetrize1DEta(mcProjEta);
            pd.hPhi_pPbMC = mcProjPhi; pd.hEta_pPbMC = mcProjEta;
        }
    }

    // self-consistent generator difference for the lower panel:
    // Powheg+EPOS (pPb) - Pythia8+MadGraph (pp)
    if (pd.hPhi_ppMC && pd.hPhi_pPbMC) {
        pd.hPhi_pPbMCDiff = (TH1D*)pd.hPhi_pPbMC->Clone(Form("pPbMCdiff_phi_%s_%s", zPt.c_str(), trkPt.c_str()));
        pd.hPhi_pPbMCDiff->Add(pd.hPhi_ppMC, -1);
        pd.hEta_pPbMCDiff = (TH1D*)pd.hEta_pPbMC->Clone(Form("pPbMCdiff_eta_%s_%s", zPt.c_str(), trkPt.c_str()));
        pd.hEta_pPbMCDiff->Add(pd.hEta_ppMC, -1);
    }

    return pd;
}

// ── Fig.4-style paper composite (CMS-HIN-23-004, arXiv:2503.19993) ─────
// 3x3 grid, panels flush in both directions, per-column y-axes, header band
// with big CMS + system/lumi + global selections, column selections inside
// top-row panels, row selections lower-left in left-column panels, legends
// in the 2nd-row panels. All text in pixel-based fonts (43/63) so sizes are
// identical across pads.

void DrawPaperComposite(PanelData panels[3][3], bool doEta,
    const char *xTitle, const char *yTitle,
    double xmin, double xmax, double sigLo, double sigHi, double yHeadroom,
    bool hasPPMC, bool hasPPbMC, bool hasHybrid, int hybridColor,
    const string &ppMCLabel, const string &pPbMCLabel,
    const string &outputFile)
{
    SetTDRStyle();
    gStyle->SetLineScalePS(1);

    const int nRows = 3, nCols = 3;
    // Pixel geometry: frame aspect ~1.37:1 as measured from the reference figure
    const int frameW = 440, frameH = 320;
    const int numW = 105;     // y tick-number strip, every column
    const int yTitleW = 65;   // rotated y-title strip, left edge only
    const int headerH = 130;  // CMS + info band (~0.4 frame heights)
    const int xStripH = 95;   // x numbers + title below the bottom row
    const int rightW = 20;    // right padding strip so the last frame edge
                              // and tick labels are not cut by the canvas
    const int colW = numW + frameW;
    const int canvasW = yTitleW + nCols * colW + rightW;
    const int canvasH = headerH + nRows * frameH + xStripH;

    const float tickPx = 27, titlePx = 33, labelPx = 30, legendPx = 26;
    const float cmsPx = 60, headerPx = 28;

    string colLabels[] = {
        "0.5 < p_{T}^{ch} < 2 GeV",
        "2 < p_{T}^{ch} < 4 GeV",
        "4 < p_{T}^{ch} < 15 GeV"
    };
    string rowLabels[] = {
        "inclusive p_{T}^{Z}",
        "p_{T}^{Z} < 30 GeV",
        "p_{T}^{Z} > 30 GeV"
    };

    TCanvas *c = new TCanvas("c", "c", canvasW, canvasH);

    auto px = [&](double x) { return x / (double)canvasW; };
    auto py = [&](double y) { return y / (double)canvasH; };

    // Column pad extents; col 0 additionally carries the y-title strip and the
    // last column carries the right padding strip
    double colX0[3], colX1[3], colLM[3], colRM[3];
    for (int col = 0; col < nCols; ++col) {
        colX0[col] = (col == 0) ? 0.0 : px(yTitleW + col * colW);
        colX1[col] = (col == nCols - 1) ? 1.0 : px(yTitleW + (col + 1) * colW);
        int padW = colW + ((col == 0) ? yTitleW : 0)
                        + ((col == nCols - 1) ? rightW : 0);
        colLM[col] = (double)(numW + ((col == 0) ? yTitleW : 0)) / padW;
        colRM[col] = (col == nCols - 1) ? (double)rightW / padW : 0.0;
    }
    // Row pad extents; bottom row additionally carries the x strip
    double rowY0[3], rowY1[3], rowBM[3];
    for (int r = 0; r < nRows; ++r) {
        double topPx = canvasH - headerH - r * frameH;
        double botPx = topPx - frameH - ((r == nRows - 1) ? xStripH : 0);
        rowY1[r] = py(topPx);
        rowY0[r] = py(botPx);
        rowBM[r] = (r == nRows - 1) ? (double)xStripH / (frameH + xStripH) : 0.0;
    }

    // Pre-pass: per-panel data extents (with max(stat, syst) envelopes).
    // DeltaEta: a COMMON below-zero fraction f for every panel so the y=0 line
    // sits at the same relative height in all subplots. Paddings reserve room
    // for the in-panel kinematic labels.
    // DeltaPhi: uniform framing anchored on the pPb data envelope — the data
    // span fills the SAME fraction of every frame, with fixed white-space
    // fractions above and below, so apparent peak heights are comparable
    // across panels by construction.
    double panelA[3][3], panelB[3][3];
    double pbMin[3][3], pbMax[3][3];
    double fBelow = 0.0;
    for (int r = 0; r < nRows; ++r) {
        for (int col = 0; col < nCols; ++col) {
            PanelData &pd = panels[r][col];
            TH1D *hpp    = doEta ? pd.hEta_pp  : pd.hPhi_pp;
            TH1D *hppb   = doEta ? pd.hEta_pPb : pd.hPhi_pPb;
            TH1D *sysPP  = doEta ? pd.topSystEta_pp  : pd.topSystPhi_pp;
            TH1D *sysPPb = doEta ? pd.topSystEta_pPb : pd.topSystPhi_pPb;
            TH1D *hMCpp  = hasPPMC  ? (doEta ? pd.hEta_ppMC  : pd.hPhi_ppMC)  : nullptr;
            TH1D *hMCppb = hasPPbMC ? (doEta ? pd.hEta_pPbMC : pd.hPhi_pPbMC) : nullptr;
            vector<TH1D*> &hyb = doEta ? pd.hEta_hybrid : pd.hPhi_hybrid;

            double gmin = 1e30, gmax = -1e30;
            auto scan = [&](TH1D *h, TH1D *sys, bool stat) {
                if (!h) return;
                for (int b = 1; b <= h->GetNbinsX(); ++b) {
                    double x = h->GetBinCenter(b);
                    if (x < xmin || x > xmax) continue;
                    double err = stat ? h->GetBinError(b) : 0.0;
                    if (sys) err = max(err, fabs(sys->GetBinContent(b)));
                    gmin = min(gmin, h->GetBinContent(b) - err);
                    gmax = max(gmax, h->GetBinContent(b) + err);
                }
            };
            scan(hppb, sysPPb, true);
            pbMin[r][col] = gmin;
            pbMax[r][col] = gmax;
            scan(hpp, sysPP, true);
            scan(hMCpp, nullptr, false);
            scan(hMCppb, nullptr, false);
            if (hasHybrid)
                for (auto *h : hyb) scan(h, nullptr, false);

            double a = max(gmax, 0.0), b = max(-gmin, 1e-12);
            double span = a + b;
            panelA[r][col] = a + 0.27 * span;   // top label strip
            // eta needs extra bottom room: its minimum sits near the Z pT labels
            panelB[r][col] = b + (doEta ? 0.24 : 0.19) * span;
            fBelow = max(fBelow,
                panelB[r][col] / (panelA[r][col] + panelB[r][col]));
        }
    }
    // Cap: keep a clear strip above y=0 for the in-panel labels and the
    // 2nd-row legends (DeltaEta data hugs zero from below, so cap tighter)
    fBelow = min(max(fBelow, 0.25), doEta ? 0.70 : 0.80);

    TPad *pads[3][3];

    for (int r = 0; r < nRows; ++r) {
        for (int col = 0; col < nCols; ++col) {
            c->cd();
            TPad *pad = new TPad(Form("paper%d_%d", r, col), "",
                colX0[col], rowY0[r], colX1[col], rowY1[r]);
            pads[r][col] = pad;
            pad->SetFillStyle(0);
            pad->SetLeftMargin(colLM[col]);
            pad->SetRightMargin(colRM[col]);
            pad->SetTopMargin(0.0);
            pad->SetBottomMargin(rowBM[r]);
            pad->SetTickx(1);
            pad->SetTicky(1);
            pad->Draw();
            pad->cd();

            PanelData &pd = panels[r][col];
            TH1D *hpp    = doEta ? pd.hEta_pp  : pd.hPhi_pp;
            TH1D *hppb   = doEta ? pd.hEta_pPb : pd.hPhi_pPb;
            TH1D *sysPP  = doEta ? pd.topSystEta_pp  : pd.topSystPhi_pp;
            TH1D *sysPPb = doEta ? pd.topSystEta_pPb : pd.topSystPhi_pPb;
            TH1D *hMCpp  = hasPPMC  ? (doEta ? pd.hEta_ppMC  : pd.hPhi_ppMC)  : nullptr;
            TH1D *hMCppb = hasPPbMC ? (doEta ? pd.hEta_pPbMC : pd.hPhi_pPbMC) : nullptr;
            vector<TH1D*> &hyb = doEta ? pd.hEta_hybrid : pd.hPhi_hybrid;

            double ylo, yhi;
            if (doEta) {
                // Common below-zero fraction fBelow: pick the tightest range
                // for this panel that satisfies both the panel's own extents
                // and the shared y=0 position
                double A = max(panelA[r][col],
                    panelB[r][col] * (1.0 - fBelow) / fBelow);
                double B = A * fBelow / (1.0 - fBelow);
                ylo = -B;
                yhi = A;
            } else {
                // Uniform framing: the pPb data envelope occupies the same
                // fraction of the frame in every panel (fixed white-space
                // fractions above/below), so apparent peak heights compare
                // directly across panels
                const double aTop = 0.23, bBot = 0.16;
                double span = pbMax[r][col] - pbMin[r][col];
                double H = span / (1.0 - aTop - bBot);
                yhi = pbMax[r][col] + aTop * H;
                ylo = pbMin[r][col] - bBot * H;
            }
            // Rows are flush: keep the outermost tick labels clear of the
            // shared frame edges. Zoom out symmetrically (both ends scaled by
            // the same factor) so the y=0 position is preserved. (Eta only —
            // for phi this would break the uniform data framing.)
            for (int it = 0; doEta && it < 3; ++it) {
                double bl, bh, bw;
                int nb;
                THLimitsFinder::Optimize(ylo, yhi, 5, bl, bh, nb, bw, "");
                double range = yhi - ylo;
                if (bl - ylo >= 0.05 * range && yhi - bh >= 0.05 * range) break;
                ylo *= 1.08;
                yhi *= 1.08;
            }

            // Axis frame
            TH1D *hFrame = (TH1D*)hpp->Clone(Form("paperframe%d_%d", r, col));
            hFrame->Reset();
            hFrame->SetDirectory(nullptr);
            hFrame->SetMinimum(ylo);
            hFrame->SetMaximum(yhi);
            TAxis *ax = hFrame->GetXaxis();
            TAxis *ay = hFrame->GetYaxis();
            ax->SetLabelFont(43);
            ax->SetLabelSize(r == nRows - 1 ? tickPx : 0);
            ax->SetTitleFont(43);
            ax->SetTitleSize(r == nRows - 1 ? titlePx + 4 : 0);
            ax->SetTitle(xTitle);
            ax->SetTitleOffset(1.2);
            ay->SetLabelFont(43);
            ay->SetLabelSize(tickPx);
            ay->SetLabelOffset(0.008);
            ay->SetNdivisions(505);
            if (!doEta) {
                // phi keeps its uniform framing, so instead of zooming away
                // from edge ticks, blank tick labels that would be sliced by
                // the flush row borders
                double bl, bh, bw;
                int nb;
                THLimitsFinder::Optimize(ylo, yhi, 5, bl, bh, nb, bw, "");
                double range = yhi - ylo;
                if (bl - ylo < 0.05 * range)
                    ay->ChangeLabel(1, -1, 0);
                if (yhi - bh < 0.05 * range)
                    ay->ChangeLabel(nb + 1, -1, 0);
            }
            ay->SetTitle(col == 0 ? yTitle : "");
            ay->SetTitleFont(43);
            ay->SetTitleSize(titlePx);
            ay->SetTitleOffset(2.15);
            hFrame->Draw("AXIS");

            // Dashed reference line at y = 0
            TLine *zeroLine = new TLine(xmin, 0, xmax, 0);
            zeroLine->SetLineColor(kBlack);
            zeroLine->SetLineStyle(7);
            zeroLine->SetLineWidth(1);
            zeroLine->Draw("SAME");

            // Generator curves (drawn under the data)
            auto drawLine = [&](TH1D *h, int color, int style) {
                if (!h) return;
                int nB = h->GetNbinsX();
                TGraph *g = new TGraph(nB);
                for (int b = 1; b <= nB; ++b)
                    g->SetPoint(b - 1, h->GetBinCenter(b), h->GetBinContent(b));
                g->SetLineColor(color);
                g->SetLineStyle(style);
                g->SetLineWidth(2);
                g->Draw("L SAME");
            };
            if (hasHybrid)
                for (size_t k = 0; k < hyb.size(); ++k)
                    drawLine(hyb[k], hybridColor, 1 + (int)k);
            drawLine(hMCpp, kGray + 3, 2);
            drawLine(hMCppb, cmsPurple, 1);

            // Systematic boxes
            if (sysPP) {
                TGraphAsymmErrors *band = BuildSystematicBand(hpp, sysPP,
                    Form("paperband_pp%d_%d", r, col), cmsBlue);
                if (band) band->Draw("2 SAME");
            }
            if (sysPPb) {
                TGraphAsymmErrors *band = BuildSystematicBand(hppb, sysPPb,
                    Form("paperband_ppb%d_%d", r, col), cmsRed);
                if (band) band->Draw("2 SAME");
            }

            // Data: filled markers in the signal window, open ("reflected") outside
            auto drawData = [&](TH1D *h, int color, int mstyle, const char *tag) {
                if (!h) return;
                TGraphErrors *gSig = HistToRegionGraph(h, sigLo, sigHi, true,
                    Form("papersig_%s%d_%d", tag, r, col));
                if (gSig) {
                    gSig->SetMarkerColor(color);
                    gSig->SetMarkerStyle(mstyle);
                    gSig->SetMarkerSize(1.3);
                    gSig->SetLineColor(color);
                    gSig->Draw("PE SAME");
                }
                TGraphErrors *gOut = HistToRegionGraph(h, sigLo, sigHi, false,
                    Form("paperout_%s%d_%d", tag, r, col));
                if (gOut) {
                    gOut->SetMarkerColor(color);
                    gOut->SetMarkerStyle(OpenMarkerStyle(mstyle));
                    gOut->SetMarkerSize(1.3);
                    gOut->SetLineColor(color);
                    gOut->Draw("PE SAME");
                }
            };
            drawData(hpp, cmsBlue, mSquareFill, "pp");
            drawData(hppb, cmsRed, mCircleFill, "ppb");

            hFrame->Draw("AXIS SAME");

            // In-panel annotations (positions relative to the frame extent)
            double fl = colLM[col], fb = rowBM[r];
            double fw = 1.0 - colRM[col] - fl;
            TLatex latex;
            latex.SetNDC();
            latex.SetTextFont(43);
            latex.SetTextSize(labelPx);
            if (r == 0) {
                // column selection in the top-left corner of the panel
                latex.SetTextAlign(13);
                latex.DrawLatex(fl + 0.09 * fw, 0.955, colLabels[col].c_str());
            }
            if (col == 0) {
                // row selection lower-left (Fig-4 placement)
                latex.SetTextAlign(11);
                latex.DrawLatex(fl + 0.045 * fw, fb + 0.065 * (1 - fb),
                    rowLabels[r].c_str());
            }
        }
    }

    // Legends in the 2nd-row panels
    {
        // middle-left: data points
        pads[1][0]->cd();
        double fl = colLM[0];
        TLegend *legData = new TLegend(fl + 0.05 * (1 - fl), 0.74,
                                       fl + 0.95 * (1 - fl), 0.94);
        legData->SetBorderSize(0);
        legData->SetFillStyle(0);
        legData->SetTextFont(43);
        legData->SetTextSize(legendPx);
        TGraph *gPPd = new TGraph(1);
        gPPd->SetMarkerColor(cmsBlue); gPPd->SetMarkerStyle(mSquareFill);
        gPPd->SetMarkerSize(1.3); gPPd->SetLineColor(cmsBlue);
        legData->AddEntry(gPPd, "pp (extrap. 8.16 TeV)", "p");
        TGraph *gPPbd = new TGraph(1);
        gPPbd->SetMarkerColor(cmsRed); gPPbd->SetMarkerStyle(mCircleFill);
        gPPbd->SetMarkerSize(1.3); gPPbd->SetLineColor(cmsRed);
        legData->AddEntry(gPPbd, "pPb (8.16 TeV)", "p");
        legData->Draw("SAME");

        // middle-center: reflected open markers
        pads[1][1]->cd();
        double fl1 = colLM[1];
        TLegend *legRefl = new TLegend(fl1 + 0.05 * (1 - fl1), 0.74,
                                       fl1 + 0.95 * (1 - fl1), 0.94);
        legRefl->SetBorderSize(0);
        legRefl->SetFillStyle(0);
        legRefl->SetTextFont(43);
        legRefl->SetTextSize(legendPx);
        TGraph *gPPr = new TGraph(1);
        gPPr->SetMarkerColor(cmsBlue); gPPr->SetMarkerStyle(mSquareLine);
        gPPr->SetMarkerSize(1.3); gPPr->SetLineColor(cmsBlue);
        legRefl->AddEntry(gPPr, "pp reflected", "p");
        TGraph *gPPbr = new TGraph(1);
        gPPbr->SetMarkerColor(cmsRed); gPPbr->SetMarkerStyle(mCircleLine);
        gPPbr->SetMarkerSize(1.3); gPPbr->SetLineColor(cmsRed);
        legRefl->AddEntry(gPPbr, "pPb reflected", "p");
        legRefl->Draw("SAME");

        // middle-right: generator curves
        pads[1][2]->cd();
        double fl2 = colLM[2];
        double fw2 = 1.0 - colRM[2] - fl2;
        int nTheory = (hasPPMC ? 1 : 0) + (hasPPbMC ? 1 : 0) + (hasHybrid ? 1 : 0);
        if (nTheory > 0) {
            TLegend *legTheory = new TLegend(fl2 + 0.05 * fw2, 0.97 - 0.08 * nTheory,
                                             fl2 + 0.95 * fw2, 0.97);
            legTheory->SetBorderSize(0);
            legTheory->SetFillStyle(0);
            legTheory->SetTextFont(43);
            legTheory->SetTextSize(legendPx);
            if (hasPPMC) {
                TGraph *g = new TGraph(1);
                g->SetLineColor(kGray + 3); g->SetLineStyle(2); g->SetLineWidth(2);
                legTheory->AddEntry(g, ppMCLabel.c_str(), "l");
            }
            if (hasPPbMC) {
                TGraph *g = new TGraph(1);
                g->SetLineColor(cmsPurple); g->SetLineStyle(1); g->SetLineWidth(2);
                legTheory->AddEntry(g, pPbMCLabel.c_str(), "l");
            }
            if (hasHybrid) {
                TGraph *g = new TGraph(1);
                g->SetLineColor(hybridColor); g->SetLineStyle(1); g->SetLineWidth(2);
                legTheory->AddEntry(g, "pPb HYBRID", "l");
            }
            legTheory->Draw("SAME");
        }
    }

    // Header band: big CMS + system/lumi block + global-selection block,
    // left-justified starting at the left edge of the first column's frame
    c->cd();
    double gridTopPx = canvasH - headerH;
    double frameLPx = yTitleW + numW;
    TLatex cmsTex;
    cmsTex.SetNDC();
    cmsTex.SetTextFont(63);
    cmsTex.SetTextSize(cmsPx);
    cmsTex.SetTextAlign(11);
    cmsTex.DrawLatex(px(frameLPx), py(gridTopPx + 38), "CMS");

    TLatex infoTex;
    infoTex.SetNDC();
    infoTex.SetTextFont(43);
    infoTex.SetTextSize(headerPx);
    infoTex.SetTextAlign(11);
    double line1 = py(gridTopPx + 68);
    double line2 = py(gridTopPx + 28);
    infoTex.DrawLatex(px(frameLPx + 220), line1, "pPb #sqrt{s_{NN}} = 8.16 TeV, 175 nb^{-1}");
    infoTex.DrawLatex(px(frameLPx + 220), line2, "pp #sqrt{s} = 5.02 TeV, 302 pb^{-1}");
    if (doEta) {
        infoTex.DrawLatex(px(frameLPx + 650), line1, "|y_{CM}| < 1.935");
        infoTex.DrawLatex(px(frameLPx + 650), line2, "|#Delta#varphi_{ch,Z}| < #pi/2");
    } else {
        infoTex.DrawLatex(px(frameLPx + 650), line1, "|y_{CM}| < 1.935");
    }

    c->Update();
    c->SaveAs(outputFile.c_str());
    cout << "Saved: " << outputFile << endl;
}

// ── Main ───────────────────────────────────────────────────────────────

int main(int argc, char *argv[]) {

    CommandLine CL(argc, argv);
    string ppTag   = CL.Get("pptag");
    string pPbTag  = CL.Get("pPbtag");
    string ppSystTag  = CL.Get("ppSystematicsTag", ppTag);
    string pPbSystTag = CL.Get("pPbSystematicsTag", pPbTag);
    string baseDir = CL.Get("BaseDir");
    string systDir = CL.Get("systematicsDir",
        "/home/kdeverea/PhysicsZHadronEEC/Systematics/20260329_pPbSystematics/output");
    string outputFile = CL.Get("output", "plots/composite/composite_deltaphi.pdf");
    bool doEta = CL.GetBool("doEta", false);
    bool includeMC = CL.GetBool("includeMC", true);
    string ppMCPrefix = CL.Get("ppMCPrefix", "pythiaMC_Gen_EExtrapolation");
    string ppMCTag = CL.Get("ppMCTag", ppTag);
    string pPbMCTag = CL.Get("pPbMCTag", pPbTag);
    bool showDiffPanel = CL.GetBool("showDiffPanel", true);
    bool includeHybrid = CL.GetBool("includeHybrid", true);
    string hybridFile = CL.Get("hybridFile",
        "/home/kdeverea/PhysicsZHadronEEC/NUMERICAL_TABLES.md");
    // comma-separated pPb sample columns; first drawn solid, then dashed, dotted, ...
    string hybridColumnsStr = CL.Get("hybridColumns", "WOn_MOn,WO_MOn");
    vector<string> hybridColumns;
    {
        stringstream ss(hybridColumnsStr);
        string tok;
        while (getline(ss, tok, ','))
            if (!tok.empty()) hybridColumns.push_back(tok);
    }
    vector<string> hybridLabels;
    for (const string &c : hybridColumns)
        hybridLabels.push_back(Form("pPb HYBRID (%s)", HybridTables::ColumnLabel(c).c_str()));

    gSystem->mkdir(gSystem->DirName(outputFile.c_str()), true);

    string trkBins[] = {"0.5_2", "2_4", "4_15"};
    string zPtBins[] = {"0_500", "0_30", "30_500"};
    string zPtLabels[] = {"inclusive p_{T}^{Z}", "p_{T}^{Z} < 30 GeV", "p_{T}^{Z} > 30 GeV"};
    int nRows = 3, nCols = 3;

    HybridTables hybridTables;
    bool hybridTablesLoaded = false;
    if (includeHybrid && !hybridFile.empty()) {
        hybridTablesLoaded = hybridTables.Load(hybridFile);
        if (!hybridTablesLoaded)
            cerr << "Warning: could not load HYBRID tables from " << hybridFile << endl;
    }

    PanelData panels[3][3]; // [row][col]
    bool hasHybrid = hybridTablesLoaded;
    for (int r = 0; r < nRows; r++) {
        for (int col = 0; col < nCols; col++) {
            cout << "Loading ZPT " << zPtBins[r] << " trkPT " << trkBins[col] << "..." << endl;
            panels[r][col] = LoadPanel(trkBins[col], zPtBins[r], baseDir, systDir,
                ppTag, pPbTag, ppSystTag, pPbSystTag,
                includeMC ? ppMCPrefix : "",
                includeMC ? ppMCTag : "",
                includeMC ? pPbMCTag : "");
            if (hybridTablesLoaded) {
                PanelData &pd = panels[r][col];
                for (size_t k = 0; k < hybridColumns.size(); ++k) {
                    TH1D *hp = hybridTables.MakeHist(zPtBins[r], trkBins[col], false,
                        hybridColumns[k], Form("hyb%zu_phi_%d_%d", k, r, col));
                    TH1D *he = hybridTables.MakeHist(zPtBins[r], trkBins[col], true,
                        hybridColumns[k], Form("hyb%zu_eta_%d_%d", k, r, col));
                    TH1D *dp = hybridTables.MakeDiffHist(zPtBins[r], trkBins[col], false,
                        hybridColumns[k], Form("hyb%zuDiff_phi_%d_%d", k, r, col));
                    TH1D *de = hybridTables.MakeDiffHist(zPtBins[r], trkBins[col], true,
                        hybridColumns[k], Form("hyb%zuDiff_eta_%d_%d", k, r, col));
                    if (!hp || !he || !dp || !de) {
                        cerr << "Warning: HYBRID table missing ZPT " << zPtBins[r]
                             << " trkPT " << trkBins[col] << " column " << hybridColumns[k]
                             << "; dropping HYBRID curves." << endl;
                        hasHybrid = false;
                        break;
                    }
                    pd.hPhi_hybrid.push_back(hp);
                    pd.hEta_hybrid.push_back(he);
                    pd.hPhi_hybridDiff.push_back(dp);
                    pd.hEta_hybridDiff.push_back(de);
                }
            }
        }
    }

    const char *xTitle, *yTitle;
    double xmin, xmax, sigLo, sigHi;
    double yHeadroom;
    if (doEta) {
        xTitle = "#Delta y_{ch,Z}";
        yTitle = "d#LT#DeltaN_{ch}#GT/d#Delta y_{ch,Z}";
        xmin = -3.87; xmax = 3.87; sigLo = 0; sigHi = 4;
        yHeadroom = 3.0;
    } else {
        xTitle = "#Delta#varphi_{ch,Z}";
        yTitle = "d#LT#DeltaN_{ch}#GT/d#Delta#varphi_{ch,Z}";
        xmin = -M_PI/2; xmax = 3*M_PI/2; sigLo = 0; sigHi = M_PI;
        yHeadroom = 1.0;
    }

    bool hasPPMC = includeMC && panels[0][0].hPhi_ppMC;
    bool hasPPbMC = includeMC && panels[0][0].hPhi_pPbMC;

    string scPythia = "P#scale[0.8]{YTHIA}8";
    string scMadGraph = "M#scale[0.8]{AD}G#scale[0.8]{RAPH}";
    string scPowheg = "P#scale[0.8]{OWHEG}";
    string scEpos = "E#scale[0.8]{POS}";
    string ppMCLabel = "pp " + scPythia + "+" + scMadGraph;
    string pPbMCLabel = "pPb " + scPowheg + "+" + scEpos;

    int hybridColor = kGreen+2;

    // Fig.4-style paper layout (no difference panels)
    if (!showDiffPanel) {
        DrawPaperComposite(panels, doEta, xTitle, yTitle, xmin, xmax,
            sigLo, sigHi, yHeadroom, hasPPMC, hasPPbMC, hasHybrid, hybridColor,
            ppMCLabel, pPbMCLabel, outputFile);
        return 0;
    }

    vector<string> labels = {"pp (extrap. 8.16 TeV)", "pPb (8.16 TeV)"};
    vector<int> markerColors = {cmsBlue, cmsRed};
    vector<int> markerStyles = {mSquareFill, mCircleFill};
    vector<int> lineColors = {cmsBlue, cmsRed};
    vector<int> lineStyles = {0, 0};
    // generator curves are legended manually per-observable (top-right panel)
    if (hasPPMC) {
        labels.push_back("");
        markerColors.push_back(kGray+3); markerStyles.push_back(0);
        lineColors.push_back(kGray+3); lineStyles.push_back(12);
    }
    if (hasPPbMC) {
        labels.push_back("");
        markerColors.push_back(cmsPurple); markerStyles.push_back(0);
        lineColors.push_back(cmsPurple); lineStyles.push_back(11);
    }
    if (hasHybrid) {
        for (size_t k = 0; k < hybridColumns.size(); ++k) {
            labels.push_back("");   // legended manually on a dedicated panel below
            markerColors.push_back(hybridColor); markerStyles.push_back(0);
            lineColors.push_back(hybridColor); lineStyles.push_back(11 + (int)k);
        }
    }

    float resultTextScale = 1.3;
    int panelModes[] = {1, 2, 3};
    float centerLeftMargin = 0.13;

    double areaLeft = 0.98 * (1 - 0.195 - 0.05);
    double areaCenter = 0.98 * (1 - centerLeftMargin - 0.05);
    double overlap = 0.04;
    double wLeft = (1.0 + 2*overlap) / (1.0 + 2.0 * areaLeft / areaCenter);
    double wCenter = wLeft * areaLeft / areaCenter;

    gStyle->SetLineScalePS(1);

    double outerLeftFrac = 0.04;
    double outerTopFrac  = 0.03;

    double topRowBorderT = 0.02;
    double otherRowBorderT = 0.003;
    double singleRowH = 600.0;
    // Rows above the bottom one drop the x-axis number/title strip; rows below
    // the top one drop the main-pad top margin (only the top row needs header
    // room). Each row is shortened by exactly the removed fraction, keeping all
    // frame pixel sizes equal and making the rows vertically adjacent.
    double innerTopMargin = 0.015;
    double rowPx[3];
    rowPx[0] = singleRowH
        * (1.0 - DiffResultRemovedFraction(resultTextScale, false, -1, -1));
    rowPx[1] = singleRowH * (1.0 - topRowBorderT + otherRowBorderT)
        * (1.0 - DiffResultRemovedFraction(resultTextScale, false, innerTopMargin, otherRowBorderT));
    rowPx[2] = singleRowH * (1.0 - topRowBorderT + otherRowBorderT)
        * (1.0 - DiffResultRemovedFraction(resultTextScale, true, innerTopMargin, otherRowBorderT));
    double styleTopMargin = gStyle->GetPadTopMargin();
    // latex/legend text in pad1 keeps its pixel size across rows: compensate the
    // top-row/other-row border difference and the smaller inner-row top margin
    double subRowTextScale = 1.0 / (1.0 - topRowBorderT + otherRowBorderT)
        * (1.0 - innerTopMargin) / (1.0 - styleTopMargin);
    auto liftY = [&](double y, int r) -> double {
        return (r == 0) ? y : y * (1.0 - innerTopMargin) / (1.0 - styleTopMargin);
    };
    int gridH = (int)(rowPx[0] + rowPx[1] + rowPx[2]);
    int canvasH = (int)(gridH / (1.0 - outerTopFrac));
    int canvasW = (int)(1440 / (1.0 - outerLeftFrac));
    TCanvas *c = new TCanvas("c", "c", canvasW, canvasH);

    double totalUsed = wLeft + 2*wCenter - 2*overlap;
    double scale = 1.0 / totalUsed;
    double sLeft = wLeft * scale;
    double sCenter = wCenter * scale;
    double sOverlap = overlap * scale;

    double gx0[] = {0, sLeft - sOverlap, sLeft + sCenter - 2*sOverlap};
    double gx1[] = {sLeft, sLeft + sCenter - sOverlap, sLeft + 2*sCenter - 2*sOverlap};
    for (int i = 0; i < 3; ++i) {
        gx0[i] = outerLeftFrac + gx0[i] * (1.0 - outerLeftFrac);
        gx1[i] = outerLeftFrac + gx1[i] * (1.0 - outerLeftFrac);
    }

    double rowFrac[3];
    for (int r = 0; r < nRows; r++) rowFrac[r] = rowPx[r] / canvasH;
    double gridTop = 1.0 - outerTopFrac;
    TPad *subPads[3][3];
    TPad *plotPads[3][3];

    for (int r = 0; r < nRows; r++) {
        double yhi = gridTop;
        for (int rr = 0; rr < r; rr++) yhi -= rowFrac[rr];
        double ylo = max(0.0, yhi - rowFrac[r]);

        for (int col = 0; col < nCols; col++) {
            c->cd();
            subPads[r][col] = new TPad(Form("sub%d_%d", r, col), "",
                gx0[col], ylo, gx1[col], yhi);
            subPads[r][col]->SetFillColor(kWhite);
            subPads[r][col]->Draw();
            subPads[r][col]->cd();

            PanelData &pd = panels[r][col];
            vector<TH1*> hists, topSyst, diffSyst, diffOverrides;
            vector<bool> suppressDiff;
            if (doEta) {
                hists = {(TH1*)pd.hEta_pp, (TH1*)pd.hEta_pPb};
                topSyst = {(TH1*)pd.topSystEta_pp, (TH1*)pd.topSystEta_pPb};
                diffSyst = {nullptr, (TH1*)pd.diffSystEta};
                diffOverrides = {nullptr, nullptr};
                suppressDiff = {false, false};
                // the pp generator curve has no difference-panel entry; the pPb
                // generator curve is differenced against the pp generator curve
                if (hasPPMC) { hists.push_back((TH1*)pd.hEta_ppMC); topSyst.push_back(nullptr); diffSyst.push_back(nullptr); diffOverrides.push_back(nullptr); suppressDiff.push_back(true); }
                if (hasPPbMC) { hists.push_back((TH1*)pd.hEta_pPbMC); topSyst.push_back(nullptr); diffSyst.push_back(nullptr); diffOverrides.push_back((TH1*)pd.hEta_pPbMCDiff); suppressDiff.push_back(false); }
                if (hasHybrid) {
                    for (size_t k = 0; k < pd.hEta_hybrid.size(); ++k) {
                        hists.push_back((TH1*)pd.hEta_hybrid[k]);
                        topSyst.push_back(nullptr);
                        diffSyst.push_back(nullptr);
                        diffOverrides.push_back((TH1*)pd.hEta_hybridDiff[k]);
                        suppressDiff.push_back(false);
                    }
                }
            } else {
                hists = {(TH1*)pd.hPhi_pp, (TH1*)pd.hPhi_pPb};
                topSyst = {(TH1*)pd.topSystPhi_pp, (TH1*)pd.topSystPhi_pPb};
                diffSyst = {nullptr, (TH1*)pd.diffSystPhi};
                diffOverrides = {nullptr, nullptr};
                suppressDiff = {false, false};
                if (hasPPMC) { hists.push_back((TH1*)pd.hPhi_ppMC); topSyst.push_back(nullptr); diffSyst.push_back(nullptr); diffOverrides.push_back(nullptr); suppressDiff.push_back(true); }
                if (hasPPbMC) { hists.push_back((TH1*)pd.hPhi_pPbMC); topSyst.push_back(nullptr); diffSyst.push_back(nullptr); diffOverrides.push_back((TH1*)pd.hPhi_pPbMCDiff); suppressDiff.push_back(false); }
                if (hasHybrid) {
                    for (size_t k = 0; k < pd.hPhi_hybrid.size(); ++k) {
                        hists.push_back((TH1*)pd.hPhi_hybrid[k]);
                        topSyst.push_back(nullptr);
                        diffSyst.push_back(nullptr);
                        diffOverrides.push_back((TH1*)pd.hPhi_hybridDiff[k]);
                        suppressDiff.push_back(false);
                    }
                }
            }

            int pm = panelModes[col];

            double bTop = (r == 0) ? -1 : otherRowBorderT;
            bool legend = (r == 0 && col == 0 && !doEta);
            plotPads[r][col] = (TPad*)PlotCMSDiffResultRegion(
                hists, topSyst, diffSyst, Form("p%d_%d", r, col),
                labels,
                lineColors, lineStyles,
                markerColors, markerStyles,
                xTitle, xmin, xmax,
                yTitle, -1, -1,
                "pPb #minus pp", -1, -1,
                sigLo, sigHi,
                0,
                false, false, true,
                0.23, resultTextScale, 0.40, yHeadroom,
                pm, 0.02, bTop, legend, diffOverrides,
                r == nRows - 1,
                (r == 0) ? -1.0 : innerTopMargin,
                suppressDiff,
                showDiffPanel
            );

            if (col > 0) {
                plotPads[r][col]->SetLeftMargin(centerLeftMargin);
                plotPads[r][col]->Modified();
                TIter nextSub(subPads[r][col]->GetListOfPrimitives());
                TObject *obj;
                while ((obj = nextSub())) {
                    if (obj->InheritsFrom("TPad") && obj != plotPads[r][col]) {
                        ((TPad*)obj)->SetLeftMargin(centerLeftMargin);
                        ((TPad*)obj)->Modified();
                        break;
                    }
                }
            }

            plotPads[r][col]->cd();

            {
                double rowScale = (r == 0) ? 1.0 : subRowTextScale;
                size_t pos = trkBins[col].find('_');
                string trkLo = trkBins[col].substr(0, pos), trkHi = trkBins[col].substr(pos+1);
                TLatex latexR;
                latexR.SetNDC();
                latexR.SetTextFont(42);
                latexR.SetTextAlign(31);
                latexR.SetTextSize(0.045 * resultTextScale * rowScale);
                float rMargin = plotPads[r][col]->GetRightMargin();
                latexR.DrawLatex(1 - rMargin - 0.06, liftY(0.80, r),
                    Form("%s < p_{T}^{ch} < %s GeV", trkLo.c_str(), trkHi.c_str()));
            }
        }
    }

    float headerSize = plotTextSize * 1.4;

    // CMS header on top-left panel only
    plotPads[0][0]->cd();
    float t = plotPads[0][0]->GetTopMargin();
    float l = plotPads[0][0]->GetLeftMargin();
    TLatex cmsLatex;
    cmsLatex.SetNDC();
    cmsLatex.SetTextFont(42);
    cmsLatex.SetTextAlign(11);
    cmsLatex.SetTextSize(headerSize);
    cmsLatex.DrawLatex(l, 1 - t + 0.015,
        "#font[61]{#scale[1.25]{CMS}} #font[52]{Preliminary}");

    // Lumi header drawn on the canvas above the right panel (avoids pad clipping)
    c->cd();
    TLatex lumiLatex;
    lumiLatex.SetNDC();
    lumiLatex.SetTextFont(42);
    lumiLatex.SetTextAlign(31);
    lumiLatex.SetTextSize(0.018);
    lumiLatex.DrawLatex(gx1[2] - 0.01, gridTop + 0.038,
        "pPb (pp) 8.16 TeV  175 nb^{-1} (302 pb^{-1})");

    // Reflected marker legend helpers
    auto makeReflLegend = [&](TPad *pad, float x1, float y1, float x2, float y2) {
        pad->cd();
        TLegend *leg = new TLegend(x1, y1, x2, y2);
        leg->SetBorderSize(0); leg->SetFillStyle(0);
        leg->SetTextFont(42); leg->SetTextSize(0.042 * resultTextScale);
        leg->SetMargin(0.12);
        TGraph *gPP = new TGraph(1);
        gPP->SetMarkerColor(cmsBlue); gPP->SetMarkerStyle(25);
        gPP->SetMarkerSize(resultTextScale); gPP->SetLineColor(cmsBlue);
        leg->AddEntry(gPP, "pp reflected", "p");
        TGraph *gPPb = new TGraph(1);
        gPPb->SetMarkerColor(cmsRed); gPPb->SetMarkerStyle(24);
        gPPb->SetMarkerSize(resultTextScale); gPPb->SetLineColor(cmsRed);
        leg->AddEntry(gPPb, "pPb reflected", "p");
        leg->Draw("SAME");
    };

    // Reflected legend on middle-row center panel
    makeReflLegend(plotPads[1][1], 0.22, 0.62, 0.92, 0.78);

    // Combined MC + HYBRID legend on top-row right panel
    {
        plotPads[0][2]->cd();
        int nEntries = (hasPPMC ? 1 : 0) + (hasPPbMC ? 1 : 0) + (hasHybrid ? 1 : 0);
        float mcTop = 0.76;
        float entryH = 0.065f;
        TLegend *legTheory = new TLegend(0.18, mcTop - entryH * nEntries, 0.90, mcTop);
        legTheory->SetBorderSize(0); legTheory->SetFillStyle(0);
        legTheory->SetTextFont(42);
        legTheory->SetTextSize(0.042 * resultTextScale);
        legTheory->SetMargin(0.12);
        if (hasPPMC) {
            TGraph *gMC1 = new TGraph(1);
            gMC1->SetLineColor(kGray+3); gMC1->SetLineStyle(2); gMC1->SetLineWidth(2);
            legTheory->AddEntry(gMC1, ppMCLabel.c_str(), "l");
        }
        if (hasPPbMC) {
            TGraph *gMC2 = new TGraph(1);
            gMC2->SetLineColor(cmsPurple); gMC2->SetLineStyle(1); gMC2->SetLineWidth(2);
            legTheory->AddEntry(gMC2, pPbMCLabel.c_str(), "l");
        }
        if (hasHybrid) {
            TGraph *gHyb = new TGraph(1);
            gHyb->SetLineColor(hybridColor); gHyb->SetLineStyle(1); gHyb->SetLineWidth(2);
            legTheory->AddEntry(gHyb, "pPb HYBRID", "l");
        }
        legTheory->Draw("SAME");
    }

    if (doEta) {
        // Data legend on top-row left panel (already drawn by PlotCMSDiffResultRegion)
        // nothing extra needed
    } else {
        // DeltaPhi: data legend already drawn by PlotCMSDiffResultRegion on left panel
    }

    string colLabels[] = {
        "0.5 < p_{T}^{ch} < 2 GeV",
        "2 < p_{T}^{ch} < 4 GeV",
        "4 < p_{T}^{ch} < 15 GeV"
    };
    string rowLabels[] = {
        "inclusive p_{T}^{Z}",
        "p_{T}^{Z} < 30 GeV",
        "p_{T}^{Z} > 30 GeV"
    };

    // pTZ + yCM labels inside plots, outer column/row labels outside
    for (int r = 0; r < nRows; r++) {
        for (int col = 0; col < nCols; col++) {
            plotPads[r][col]->cd();
            TLatex latex;
            latex.SetNDC();
            latex.SetTextFont(42);
            latex.SetTextAlign(11);
            double kinRowScale = (r == 0) ? 1.0 : subRowTextScale;
            float kinTextSize = 0.045 * resultTextScale * kinRowScale;
            latex.SetTextSize(kinTextSize);
            float lm = plotPads[r][col]->GetLeftMargin();
            float labelY = liftY(0.80, r);
            latex.DrawLatex(lm + 0.05, labelY, zPtLabels[r].c_str());
            if (r == 0 && col == 0) {
                labelY -= 0.08;
                float ycmSize = 0.052 * resultTextScale;
                latex.SetTextSize(ycmSize);
                if (doEta) {
                    latex.DrawLatex(lm + 0.05, labelY, "|y_{CM}| < 1.935");
                    labelY -= 0.08;
                    latex.DrawLatex(lm + 0.05, labelY,
                        "|#Delta#varphi_{ch,Z}| < #frac{#pi}{2}");
                } else
                    latex.DrawLatex(lm + 0.05, labelY, "|y_{CM}| < 1.935");
            }
        }
    }
    // Outer column labels
    c->cd();
    TLatex colTex;
    colTex.SetNDC(); colTex.SetTextFont(42);
    colTex.SetTextAlign(21); colTex.SetTextSize(0.022);
    for (int col = 0; col < nCols; col++) {
        double cx = 0.5 * (gx0[col] + gx1[col]);
        colTex.DrawLatex(cx, gridTop + 0.008, colLabels[col].c_str());
    }
    // Outer row labels
    c->cd();
    TLatex rowTex;
    rowTex.SetNDC(); rowTex.SetTextFont(42);
    rowTex.SetTextAlign(22); rowTex.SetTextAngle(90);
    rowTex.SetTextSize(0.022);
    for (int r = 0; r < nRows; r++) {
        double ryhi = gridTop;
        for (int rr = 0; rr < r; rr++) ryhi -= rowFrac[rr];
        double rylo = max(0.0, ryhi - rowFrac[r]);
        double cy = 0.5 * (rylo + ryhi);
        rowTex.DrawLatex(outerLeftFrac * 0.4, cy, rowLabels[r].c_str());
    }

    c->Update();
    c->SaveAs(outputFile.c_str());
    cout << "Saved: " << outputFile << endl;
    return 0;
}
