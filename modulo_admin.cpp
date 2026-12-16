#include "modulo_admin.h"
#include "telas.h"
#include "banco.h"
#include "cliente.h"
#include "crm_clientes.h"
#include "crm_produtos.h"
#include "modulos.h"
#include "gerenciadorFinanceiro.h"

#include "imgui.h"
#include "sqlite3.h"

#include <string>
#include <vector>
#include <cstdio>
#include <cstring>
#include <algorithm>

extern GerenciadorFinanceiro gerenciadorFinanceiro;

bool exportarRelatorioExecutivoHTML(const DadosRelatorioExecutivo &dados)
{
    std::string nomeHtml = "relatorio_executivo_" + dados.slugEstabelecimento + "_" + dados.slugPeriodo + ".html";
    FILE *fp = fopen(nomeHtml.c_str(), "wb");
    if (!fp)
        return false;

    double pctServ = (dados.faturamentoTotal > 0.0) ? (dados.totalServicos / dados.faturamentoTotal) * 100.0 : 0.0;
    double pctProd = (dados.faturamentoTotal > 0.0) ? (dados.totalProdutos / dados.faturamentoTotal) * 100.0 : 0.0;

    struct StatGrupo
    {
        std::string nome;
        int qtd = 0;
        double valor = 0.0;
    };
    std::vector<StatGrupo> canais, topServicos, topProdutos, topClientes;
    double fatDiaSemana[7] = {0};
    int qtdDiaSemana[7] = {0};
    double fatTurno[3] = {0};

    auto addStat = [](std::vector<StatGrupo> &vec, const std::string &nome, int q, double v)
    {
        for (auto &s : vec)
        {
            if (s.nome == nome)
            {
                s.qtd += q;
                s.valor += v;
                return;
            }
        }
        vec.push_back({nome, q, v});
    };

    for (const auto &cmd : dados.comandas)
    {
        addStat(canais, cmd.origem, 1, cmd.valorTotal);

        std::string cliLower = cmd.cliente;
        for (auto &c : cliLower)
            c = (char)tolower((unsigned char)c);
        if (cliLower != "cliente balcao" && cliLower != "cliente" && cliLower != "consumidor" && cliLower.size() > 2)
        {
            addStat(topClientes, cmd.cliente, 1, cmd.valorTotal);
        }

        if (cmd.dataHora.size() >= 10)
        {
            int ano = 0, mes = 0, dia = 0, hora = 12;
            if (sscanf(cmd.dataHora.c_str(), "%d-%d-%d %d", &ano, &mes, &dia, &hora) >= 3)
            {
                static int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
                int y = ano - (mes < 3);
                int dow = (y + y / 4 - y / 100 + y / 400 + t[mes - 1] + dia) % 7;
                if (dow >= 0 && dow < 7)
                {
                    fatDiaSemana[dow] += cmd.valorTotal;
                    qtdDiaSemana[dow]++;
                }

                if (hora >= 6 && hora < 12)
                    fatTurno[0] += cmd.valorTotal;
                else if (hora >= 12 && hora < 18)
                    fatTurno[1] += cmd.valorTotal;
                else
                    fatTurno[2] += cmd.valorTotal;
            }
        }
    }

    for (const auto &it : dados.itensBrutos)
    {
        std::string nomeLimpo = it.descricao;
        size_t posTel = nomeLimpo.find(" - Tel:");
        if (posTel == std::string::npos)
            posTel = nomeLimpo.find(" Tel:");
        if (posTel != std::string::npos)
            nomeLimpo = nomeLimpo.substr(0, posTel);

        size_t posQtd = nomeLimpo.rfind(" (");
        int qtdItem = 1;
        if (posQtd != std::string::npos && nomeLimpo.back() == ')')
        {
            int qTmp = atoi(nomeLimpo.substr(posQtd + 2).c_str());
            if (qTmp > 0)
                qtdItem = qTmp;
            nomeLimpo = nomeLimpo.substr(0, posQtd);
        }

        if (!nomeLimpo.empty())
            nomeLimpo[0] = (char)toupper((unsigned char)nomeLimpo[0]);

        if (it.categoria == "Produto")
            addStat(topProdutos, nomeLimpo, qtdItem, it.valor);
        else
            addStat(topServicos, nomeLimpo, qtdItem, it.valor);
    }

    auto sortPorValor = [](const StatGrupo &a, const StatGrupo &b)
    { return a.valor > b.valor; };
    std::sort(canais.begin(), canais.end(), sortPorValor);
    std::sort(topServicos.begin(), topServicos.end(), sortPorValor);
    std::sort(topProdutos.begin(), topProdutos.end(), sortPorValor);
    std::sort(topClientes.begin(), topClientes.end(), sortPorValor);

    double maxMes = 1.0;
    for (const auto &m : dados.resumoMensal)
        if ((m.servicos + m.produtos) > maxMes)
            maxMes = (m.servicos + m.produtos);

    double maxCad = 1.0;
    for (const auto &rc : dados.resumoCadeiras)
        if ((rc.servicos + rc.produtos) > maxCad)
            maxCad = (rc.servicos + rc.produtos);

    fprintf(fp,
            "<!DOCTYPE html><html lang='pt-BR'><head><meta charset='UTF-8'>"
            "<title>Relatorio Executivo - %s</title>"
            "<style>"
            "body{font-family:'Segoe UI',Arial,sans-serif;background:#f1f5f9;color:#1e293b;margin:0;padding:24px;}"
            ".container{max-width:1040px;margin:auto;background:#fff;padding:32px;border-radius:14px;box-shadow:0 4px 24px rgba(0,0,0,0.07);}"
            ".header{display:flex;justify-content:space-between;align-items:center;border-bottom:2px solid #e2e8f0;padding-bottom:16px;margin-bottom:24px;}"
            ".header h1{margin:0;font-size:22px;color:#0f172a;}"
            ".kpis{display:grid;grid-template-columns:repeat(4,1fr);gap:14px;margin-bottom:24px;}"
            ".card{background:#f8fafc;border:1px solid #e2e8f0;border-radius:10px;padding:15px;border-top:4px solid #94a3b8;}"
            ".card span{font-size:11px;color:#64748b;text-transform:uppercase;font-weight:700;letter-spacing:0.5px;}"
            ".card strong{display:block;font-size:22px;margin:6px 0 2px 0;color:#0f172a;}"
            ".c-serv{border-top-color:#0ea5e9;} .c-serv strong{color:#0284c7;}"
            ".c-prod{border-top-color:#f59e0b;} .c-prod strong{color:#d97706;}"
            ".c-tot{border-top-color:#10b981;} .c-tot strong{color:#059669;}"
            ".c-tkt{border-top-color:#8b5cf6;} .c-tkt strong{color:#6d28d9;}"
            ".grid-2{display:grid;grid-template-columns:1fr 1fr;gap:20px;margin-bottom:20px;}"
            ".box{border:1px solid #e2e8f0;border-radius:10px;padding:18px;background:#fff;break-inside:avoid;}"
            ".box h3{margin:0 0 4px 0;font-size:15px;color:#0f172a;}"
            ".box .sub{font-size:12px;color:#64748b;margin-bottom:14px;display:block;}"
            ".bar-row{margin-bottom:11px;} .bar-label{display:flex;justify-content:space-between;font-size:12.5px;margin-bottom:4px;font-weight:600;}"
            ".bar-bg{background:#e2e8f0;height:12px;border-radius:6px;overflow:hidden;display:flex;}"
            ".bar-s{background:#0ea5e9;height:100%%;} .bar-p{background:#f59e0b;height:100%%;}"
            ".week-chart{display:flex;align-items:flex-end;justify-content:space-between;height:130px;padding-top:20px;gap:8px;}"
            ".week-col{flex:1;display:flex;flex-direction:column;align-items:center;height:100%%;justify-content:flex-end;}"
            ".week-bar{width:100%%;max-width:36px;background:linear-gradient(180deg,#0ea5e9,#0284c7);border-radius:6px 6px 0 0;min-height:4px;}"
            ".week-val{font-size:10px;font-weight:700;color:#334155;margin-bottom:4px;}"
            ".week-lbl{font-size:11px;font-weight:600;color:#64748b;margin-top:6px;}"
            "table{width:100%%;border-collapse:collapse;font-size:12.5px;}"
            "th{background:#f8fafc;color:#475569;text-align:left;padding:8px 10px;border-bottom:2px solid #e2e8f0;font-size:11px;text-transform:uppercase;}"
            "td{padding:8px 10px;border-bottom:1px solid #f1f5f9;} tr:nth-child(even){background:#fafbfc;}"
            ".badge{background:#e2e8f0;color:#334155;padding:2px 7px;border-radius:5px;font-weight:600;font-size:11px;}"
            ".insight-box{background:#eff6ff;border-left:4px solid #0284c7;padding:12px 16px;border-radius:8px;margin-bottom:22px;font-size:13px;color:#1e3a8a;}"
            "@media print{body{background:#fff;padding:0;}.container{box-shadow:none;padding:0;}.no-print{display:none;}}"
            "</style></head><body><div class='container'>"
            "<div class='header'><div><h1>Relatorio Executivo de Desempenho</h1>"
            "<small style='color:#64748b'>Estabelecimento: <b>%s</b> &bull; Periodo: <b>%s</b></small></div>"
            "<button class='no-print' onclick='window.print()' style='background:#0f172a;color:#fff;border:none;padding:10px 18px;border-radius:8px;cursor:pointer;font-weight:600;'>Imprimir / Salvar PDF</button></div>",
            dados.nomeEstabelecimento.c_str(), dados.nomeEstabelecimento.c_str(), dados.nomePeriodo.c_str());

    fprintf(fp,
            "<div class='kpis'>"
            "<div class='card c-tot'><span>Faturamento Total</span><strong>R$ %.2f</strong><small>%d atendimentos/vendas</small></div>"
            "<div class='card c-serv'><span>Receita de Servicos</span><strong>R$ %.2f</strong><small>%.1f%% do faturamento</small></div>"
            "<div class='card c-prod'><span>Receita de Produtos</span><strong>R$ %.2f</strong><small>%.1f%% do faturamento</small></div>"
            "<div class='card c-tkt'><span>Ticket Medio</span><strong>R$ %.2f</strong><small>Gasto medio por cliente</small></div>"
            "</div>",
            dados.faturamentoTotal, (int)dados.comandas.size(), dados.totalServicos, pctServ, dados.totalProdutos, pctProd, dados.ticketMedio);

    const char *nomesDias[] = {"Domingo", "Segunda", "Terca", "Quarta", "Quinta", "Sexta", "Sabado"};
    int melhorDia = 0;
    for (int d = 1; d < 7; d++)
        if (fatDiaSemana[d] > fatDiaSemana[melhorDia])
            melhorDia = d;
    std::string campeaoServ = !topServicos.empty() ? topServicos[0].nome : "N/A";
    std::string campeaoProd = !topProdutos.empty() ? topProdutos[0].nome : "N/A";
    std::string campeaoCad = !dados.resumoCadeiras.empty() ? dados.resumoCadeiras[0].nomeUnidade : "N/A";

    fprintf(fp,
            "<div class='insight-box'><b>Resumo Rapido do Negocio:</b> "
            "O maior faturamento individual e de <b>%s</b>. "
            "Seu carro-chefe em servicos e <b>%s</b> e o item mais vendido no estoque e <b>%s</b>. "
            "O dia da semana com maior movimento e <b>%s</b> (R$ %.2f).</div>",
            campeaoCad.c_str(), campeaoServ.c_str(), campeaoProd.c_str(), nomesDias[melhorDia], fatDiaSemana[melhorDia]);

    fprintf(fp, "<div class='box' style='margin-bottom:20px;'><h3>Desempenho por Cadeira / Profissional</h3>"
                "<span class='sub'>Comparativo individual de faturamento (Azul: Servicos | Laranja: Produtos)</span>");
    for (const auto &rc : dados.resumoCadeiras)
    {
        double totCad = rc.servicos + rc.produtos;
        double pctTotalCad = (dados.faturamentoTotal > 0.0) ? (totCad / dados.faturamentoTotal) * 100.0 : 0.0;
        double wS = (rc.servicos / maxCad) * 100.0;
        double wP = (rc.produtos / maxCad) * 100.0;
        fprintf(fp,
                "<div class='bar-row'><div class='bar-label'>"
                "<span>%s (%d atend. &bull; %.1f%% do total)</span>"
                "<span>Serv: R$ %.2f | Prod: R$ %.2f | <b>Total: R$ %.2f</b></span></div>"
                "<div class='bar-bg'><div class='bar-s' style='width:%.1f%%'></div>"
                "<div class='bar-p' style='width:%.1f%%'></div></div></div>",
                rc.nomeUnidade.c_str(), rc.qtdComandas, pctTotalCad,
                rc.servicos, rc.produtos, totCad, wS, wP);
    }
    fprintf(fp, "</div>");

    double circ = 251.2;
    double dashServ = (pctServ / 100.0) * circ;
    fprintf(fp,
            "<div class='grid-2'>"
            "<div class='box'><h3>Composicao da Receita</h3><span class='sub'>Proporcao entre Servicos e Produtos</span>"
            "<div style='display:flex;align-items:center;gap:24px;'>"
            "<svg width='130' height='130' viewBox='0 0 100 100'>"
            "<circle cx='50' cy='50' r='40' fill='transparent' stroke='#f59e0b' stroke-width='16'/>"
            "<circle cx='50' cy='50' r='40' fill='transparent' stroke='#0ea5e9' stroke-width='16' "
            "stroke-dasharray='%.1f %.1f' transform='rotate(-90 50 50)'/>"
            "<text x='50' y='54' text-anchor='middle' font-size='13' font-weight='bold' fill='#0f172a'>%.0f%%</text>"
            "</svg>"
            "<div style='flex:1;font-size:13px;'>"
            "<div style='margin-bottom:10px;'><span style='display:inline-block;width:12px;height:12px;background:#0ea5e9;border-radius:3px;margin-right:6px;'></span><b>Servicos:</b> R$ %.2f (%.1f%%)</div>"
            "<div style='margin-bottom:14px;'><span style='display:inline-block;width:12px;height:12px;background:#f59e0b;border-radius:3px;margin-right:6px;'></span><b>Produtos:</b> R$ %.2f (%.1f%%)</div>"
            "<hr style='border:none;border-top:1px solid #e2e8f0;margin:8px 0;'>"
            "<small style='color:#64748b'><b>Por Canal de Venda:</b><br>",
            dashServ, circ, pctServ, dados.totalServicos, pctServ, dados.totalProdutos, pctProd);

    for (const auto &c : canais)
    {
        double pCanal = (dados.faturamentoTotal > 0) ? (c.valor / dados.faturamentoTotal) * 100.0 : 0.0;
        fprintf(fp, "&bull; %s: <b>R$ %.2f</b> (%.0f%%)<br>", c.nome.c_str(), c.valor, pCanal);
    }
    fprintf(fp, "</small></div></div></div>");

    fprintf(fp, "<div class='box'><h3>Evolucao Mensal</h3><span class='sub'>Comparativo mes a mes (Azul: Servicos | Laranja: Produtos)</span>");
    for (int i = (int)dados.resumoMensal.size() - 1; i >= 0; i--)
    {
        const auto &m = dados.resumoMensal[i];
        double wS = (m.servicos / maxMes) * 100.0;
        double wP = (m.produtos / maxMes) * 100.0;
        fprintf(fp,
                "<div class='bar-row'><div class='bar-label'><span>%s (%d cmd)</span><span>R$ %.2f</span></div>"
                "<div class='bar-bg'><div class='bar-s' style='width:%.1f%%'></div>"
                "<div class='bar-p' style='width:%.1f%%'></div></div></div>",
                m.mesAno.c_str(), m.qtdComandas, (m.servicos + m.produtos), wS, wP);
    }
    fprintf(fp, "</div></div>");

    fprintf(fp, "<div class='grid-2'>");
    fprintf(fp, "<div class='box'><h3>Top 5 Servicos Mais Rentaveis</h3><span class='sub'>Servicos que mais geraram faturamento</span>");
    double maxS = (!topServicos.empty() && topServicos[0].valor > 0) ? topServicos[0].valor : 1.0;
    int limS = std::min(5, (int)topServicos.size());
    for (int i = 0; i < limS; i++)
    {
        double w = (topServicos[i].valor / maxS) * 100.0;
        fprintf(fp, "<div class='bar-row'><div class='bar-label'><span>%d. %s (%dx)</span><span>R$ %.2f</span></div>"
                    "<div class='bar-bg'><div class='bar-s' style='width:%.1f%%'></div></div></div>",
                i + 1, topServicos[i].nome.c_str(), topServicos[i].qtd, topServicos[i].valor, w);
    }
    if (limS == 0)
        fprintf(fp, "<small>Sem dados de servicos.</small>");
    fprintf(fp, "</div>");

    fprintf(fp, "<div class='box'><h3>Top 5 Produtos Mais Vendidos</h3><span class='sub'>Itens de estoque/balcao com maior saida</span>");
    double maxP = (!topProdutos.empty() && topProdutos[0].valor > 0) ? topProdutos[0].valor : 1.0;
    int limP = std::min(5, (int)topProdutos.size());
    for (int i = 0; i < limP; i++)
    {
        double w = (topProdutos[i].valor / maxP) * 100.0;
        fprintf(fp, "<div class='bar-row'><div class='bar-label'><span>%d. %s (%d un)</span><span>R$ %.2f</span></div>"
                    "<div class='bar-bg'><div class='bar-p' style='width:%.1f%%'></div></div></div>",
                i + 1, topProdutos[i].nome.c_str(), topProdutos[i].qtd, topProdutos[i].valor, w);
    }
    if (limP == 0)
        fprintf(fp, "<small>Sem dados de produtos.</small>");
    fprintf(fp, "</div></div>");

    fprintf(fp, "<div class='grid-2'>");
    fprintf(fp, "<div class='box'><h3>Movimento por Dia da Semana</h3><span class='sub'>Faturamento acumulado por dia</span><div class='week-chart'>");
    const char *siglasDias[] = {"Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "Sab"};
    double maxDia = 1.0;
    for (int d = 0; d < 7; d++)
        if (fatDiaSemana[d] > maxDia)
            maxDia = fatDiaSemana[d];
    for (int d = 0; d < 7; d++)
    {
        double pctH = (fatDiaSemana[d] / maxDia) * 85.0;
        fprintf(fp, "<div class='week-col'><span class='week-val'>R$%.0f</span>"
                    "<div class='week-bar' style='height:%.1f%%' title='%d comandas'></div>"
                    "<span class='week-lbl'>%s</span></div>",
                fatDiaSemana[d], pctH, qtdDiaSemana[d], siglasDias[d]);
    }
    fprintf(fp, "</div><div style='margin-top:14px;padding-top:10px;border-top:1px solid #e2e8f0;display:flex;justify-content:space-between;font-size:12px;'>"
                "<span><b>Manha:</b> R$ %.2f</span><span><b>Tarde:</b> R$ %.2f</span><span><b>Noite:</b> R$ %.2f</span></div></div>",
            fatTurno[0], fatTurno[1], fatTurno[2]);

    fprintf(fp, "<div class='box'><h3>Clientes Mais Frequentes</h3><span class='sub'>Ranking por valor gasto (exceto balcao)</span>"
                "<table><tr><th>Cliente</th><th>Visitas</th><th>Total Gasto</th></tr>");
    int limC = std::min(6, (int)topClientes.size());
    for (int i = 0; i < limC; i++)
    {
        fprintf(fp, "<tr><td><b>%s</b></td><td>%dx</td><td style='color:#059669;'><b>R$ %.2f</b></td></tr>",
                topClientes[i].nome.c_str(), topClientes[i].qtd, topClientes[i].valor);
    }
    if (limC == 0)
        fprintf(fp, "<tr><td colspan='3'>Nenhum cliente identificado no periodo.</td></tr>");
    fprintf(fp, "</table></div></div>");

    int limiteTabela = dados.incluirExtratoCompleto ? (int)dados.comandas.size() : std::min(10, (int)dados.comandas.size());
    const char *tituloTabela = dados.incluirExtratoCompleto ? "Extrato Completo de Comandas e Atendimentos" : "Ultimas 10 Comandas Fechadas (Amostra Recente)";

    fprintf(fp, "<div class='box' style='margin-top:20px;'><h3>%s</h3>"
                "<span class='sub'>Mostrando %d de %d comandas do periodo</span><table>"
                "<tr><th>Cmd</th><th>Data/Hora</th><th>Cliente</th><th>Cadeira</th><th>Resumo</th><th>Total</th></tr>",
            tituloTabela, limiteTabela, (int)dados.comandas.size());

    for (int i = 0; i < limiteTabela; i++)
    {
        const auto &cmd = dados.comandas[i];
        fprintf(fp, "<tr><td><b>#%d</b></td><td style='white-space:nowrap'>%s</td><td><b>%s</b></td><td><span class='badge'>%s</span></td><td>",
                cmd.numeroComanda, cmd.dataHora.c_str(), cmd.cliente.c_str(), cmd.unidade.c_str());

        for (size_t k = 0; k < cmd.itensDetalhados.size(); k++)
        {
            if (k > 0)
                fprintf(fp, " + ");
            fprintf(fp, "%s", cmd.itensDetalhados[k].c_str());
        }
        fprintf(fp, "</td><td style='white-space:nowrap;color:#059669;'><b>R$ %.2f</b></td></tr>", cmd.valorTotal);
    }
    fprintf(fp, "</table></div></div></body></html>");
    fclose(fp);

    std::string cmdAbrir = "start \"\" \"" + nomeHtml + "\"";
    system(cmdAbrir.c_str());
    return true;
}

void RenderizarPainelAdmin(sqlite3 *db, int usuario_id)
{
    ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.5f, 1.0f), "[Central Administrativa - Gestao Global do CRM]");
    ImGui::Spacing();

    if (ImGui::BeginChild("AreaCentralAdmin", ImVec2(0, -45), true))
    {
        if (ImGui::BeginTabBar("AbasAdminPrincipal"))
        {
            // =================================================================
            // ABA 1: ESTABELECIMENTOS CADASTRADOS
            // =================================================================
            if (ImGui::BeginTabItem("Estabelecimentos / Clientes"))
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.5f, 1.0f), "Estabelecimentos Ativos no Sistema");
                ImGui::Separator();
                ImGui::Spacing();

                auto clientes = obterListaClientes();

                if (clientes.empty())
                {
                    ImGui::TextDisabled("Nenhum estabelecimento cadastrado no momento.");
                }
                // Aumentamos para 5 colunas para visualizar a terminologia configurada
                else if (ImGui::BeginTable("TabelaEstabelecimentosAdmin", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp, ImVec2(0, -10)))
                {
                    ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 45.0f);
                    ImGui::TableSetupColumn("Usuario / Login");
                    ImGui::TableSetupColumn("Nome de Exibicao");
                    ImGui::TableSetupColumn("Modulo / Nicho");
                    ImGui::TableSetupColumn("Terminologia (Posto / Prof.)");
                    ImGui::TableHeadersRow();

                    for (const auto &c : clientes)
                    {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("%d", c.id);
                        ImGui::TableSetColumnIndex(1);
                        ImGui::Text("%s", c.username.c_str());
                        ImGui::TableSetColumnIndex(2);
                        ImGui::Text("%s", c.nomeExibicao.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "%s", c.tipoNegocio.c_str());
                        ImGui::TableSetColumnIndex(4);
                        ImGui::TextDisabled("%s / %s", c.nomePosto.c_str(), c.nomeProfissional.c_str());
                    }
                    ImGui::EndTable();
                }
                ImGui::EndTabItem();
            }

            // =================================================================
            // ABA 2: CADASTRAR NOVO ACESSO
            // =================================================================
            if (ImGui::BeginTabItem("Cadastrar Novo Acesso"))
            {
                static char novoUser[64] = "";
                static char novaSenha[64] = "";
                static char novoNomeExibicao[128] = "";
                static char cpfAdmin[32] = "";

                // Novos campos editáveis de terminologia
                static char nomePosto[64] = "Cadeira";
                static char nomeProfissional[64] = "Barbeiro";

                static int tipoSelecionado = 0;
                static int nichoSelecionado = 0;
                static char msgRetorno[128] = "";
                static bool sucesso = false;

                ImGui::Spacing();
                ImGui::Text("Criar novo login de estabelecimento ou administrador:");
                ImGui::Separator();
                ImGui::Spacing();

                ImGui::SetNextItemWidth(320.0f);
                ImGui::InputText("Usuario / Login", novoUser, IM_ARRAYSIZE(novoUser));

                ImGui::SetNextItemWidth(320.0f);
                ImGui::InputText("Senha", novaSenha, IM_ARRAYSIZE(novaSenha), ImGuiInputTextFlags_Password);

                ImGui::SetNextItemWidth(320.0f);
                ImGui::InputText("Nome de Exibicao", novoNomeExibicao, IM_ARRAYSIZE(novoNomeExibicao));

                ImGui::Spacing();
                ImGui::Text("Tipo de Perfil:");
                ImGui::SameLine();
                ImGui::RadioButton("Estabelecimento (Cliente)", &tipoSelecionado, 0);
                ImGui::SameLine();
                ImGui::RadioButton("Administrador", &tipoSelecionado, 1);

                ImGui::Spacing();

                if (tipoSelecionado == 0)
                {
                    const char *nichos[] = {"Barbearia", "Salao / Estetica", "Clinica / Consultorio", "Restaurante / Lanchonete", "Geral"};
                    ImGui::SetNextItemWidth(320.0f);

                    // Quando muda o nicho no Combo, preenche automaticamente os defaults (mas mantém editável!)
                    if (ImGui::Combo("Modulo / Nicho", &nichoSelecionado, nichos, IM_ARRAYSIZE(nichos)))
                    {
                        switch (nichoSelecionado)
                        {
                        case 0: // Barbearia
                            strcpy(nomePosto, "Cadeira");
                            strcpy(nomeProfissional, "Barbeiro");
                            break;
                        case 1: // Salao / Estetica
                            strcpy(nomePosto, "Bancada");
                            strcpy(nomeProfissional, "Profissional");
                            break;
                        case 2: // Clinica / Consultorio
                            strcpy(nomePosto, "Sala");
                            strcpy(nomeProfissional, "Especialista");
                            break;
                        case 3: // Restaurante / Lanchonete
                            strcpy(nomePosto, "Mesa");
                            strcpy(nomeProfissional, "Atendente");
                            break;
                        default: // Geral
                            strcpy(nomePosto, "Estacao");
                            strcpy(nomeProfissional, "Responsavel");
                            break;
                        }
                    }

                    ImGui::Spacing();
                    ImGui::TextColored(ImVec4(0.6f, 0.8f, 1.0f, 1.0f), "Personalizacao de Termos (Editavel):");

                    ImGui::SetNextItemWidth(320.0f);
                    ImGui::InputText("Nome do Posto / Espaco", nomePosto, IM_ARRAYSIZE(nomePosto));
                    ImGui::SameLine();
                    ImGui::TextDisabled("(Ex: Cadeira, Bancada, Sala, Mesa)");

                    ImGui::SetNextItemWidth(320.0f);
                    ImGui::InputText("Nome do Profissional", nomeProfissional, IM_ARRAYSIZE(nomeProfissional));
                    ImGui::SameLine();
                    ImGui::TextDisabled("(Ex: Barbeiro, Cabeleireira, Doutor)");
                }
                else
                {
                    ImGui::SetNextItemWidth(320.0f);
                    ImGui::InputText("CPF / Identificacao", cpfAdmin, IM_ARRAYSIZE(cpfAdmin));
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                if (ImGui::Button("Salvar Novo Usuario", ImVec2(180, 32)))
                {
                    if (strlen(novoUser) > 0 && strlen(novaSenha) > 0)
                    {
                        std::string tipoStr = (tipoSelecionado == 1) ? "ADMIN" : "CLIENTE";
                        const char *nichosArr[] = {"Barbearia", "Salao / Estetica", "Clinica / Consultorio", "Restaurante / Lanchonete", "Geral"};
                        std::string nichoStr = (tipoSelecionado == 0) ? nichosArr[nichoSelecionado] : "Sistema";
                        std::string cpfStr = (tipoSelecionado == 1) ? cpfAdmin : "";
                        std::string exibicaoStr = (strlen(novoNomeExibicao) > 0) ? novoNomeExibicao : novoUser;

                        // Fallback de segurança caso deixem em branco
                        std::string postoStr = (strlen(nomePosto) > 0) ? nomePosto : "Estacao";
                        std::string profStr = (strlen(nomeProfissional) > 0) ? nomeProfissional : "Profissional";

                        if (tipoSelecionado == 1 && cpfStr.empty())
                        {
                            strcpy(msgRetorno, "Erro: Informe o CPF do Administrador.");
                            sucesso = false;
                        }
                        // Passando postoStr e profStr para gravar no banco
                        else if (cadastrarNovoUsuario(novoUser, novaSenha, tipoStr, exibicaoStr, nichoStr, cpfStr, postoStr, profStr))
                        {
                            strcpy(msgRetorno, "Usuario cadastrado com sucesso!");
                            sucesso = true;
                            memset(novoUser, 0, sizeof(novoUser));
                            memset(novaSenha, 0, sizeof(novaSenha));
                            memset(novoNomeExibicao, 0, sizeof(novoNomeExibicao));
                            memset(cpfAdmin, 0, sizeof(cpfAdmin));
                        }
                        else
                        {
                            strcpy(msgRetorno, "Erro: Usuario ou CPF ja existe no banco.");
                            sucesso = false;
                        }
                    }
                    else
                    {
                        strcpy(msgRetorno, "Preencha Usuario e Senha.");
                        sucesso = false;
                    }
                }

                if (strlen(msgRetorno) > 0)
                {
                    ImGui::Spacing();
                    ImGui::TextColored(sucesso ? ImVec4(0.2f, 1.0f, 0.4f, 1.0f) : ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "%s", msgRetorno);
                }

                ImGui::EndTabItem();
            }
        }
        // =================================================================
        // ABA 3: FINANCEIRO & RELATÓRIOS POR COMANDA (FONTE ÚNICA)
        // =================================================================
        if (ImGui::BeginTabItem("Financeiro & Relatorios"))
        {
            static int filtroClienteIdx = 0; // 0 = Todos, >=1 = Estabelecimentos
            static int filtroPeriodoIdx = 2; // 0 = Hoje, 1 = Mes Atual, 2 = Ano Atual, 3 = Todo o Historico
            static char msgStatusFin[200] = "";
            static bool incluirExtratoCompleto = false;

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "Dashboard Financeiro & Comandas Fechadas");
            ImGui::Separator();
            ImGui::Spacing();

            auto listaClientes = obterListaClientes();
            std::vector<std::string> nomesCombo = {"Todos os Estabelecimentos"};
            std::vector<std::string> nomesSlug = {"geral"};
            std::vector<std::string> tiposNegocio = {"Geral"};
            std::vector<int> idsFiltro = {-1};

            for (const auto &cli : listaClientes)
            {
                if (cli.tipoNegocio == "Sistema")
                    continue;

                nomesCombo.push_back(cli.nomeExibicao + " (" + cli.tipoNegocio + ")");
                nomesSlug.push_back(cli.username);
                tiposNegocio.push_back(cli.tipoNegocio);
                idsFiltro.push_back(cli.id);
            }

            if (filtroClienteIdx >= (int)nomesCombo.size())
                filtroClienteIdx = 0;

            ImGui::Text("Estabelecimento:");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(260.0f);
            if (ImGui::BeginCombo("##FiltroEstab", nomesCombo[filtroClienteIdx].c_str()))
            {
                for (int i = 0; i < (int)nomesCombo.size(); i++)
                {
                    bool sel = (filtroClienteIdx == i);
                    if (ImGui::Selectable(nomesCombo[i].c_str(), sel))
                    {
                        filtroClienteIdx = i;
                        msgStatusFin[0] = '\0';
                    }
                }
                ImGui::EndCombo();
            }

            ImGui::SameLine();
            ImGui::Text("  Periodo:");
            ImGui::SameLine();
            const char *periodos[] = {"Hoje", "Mes Atual", "Ano Atual", "Todo o Historico"};
            const char *periodosSlug[] = {"hoje", "mes_atual", "ano_atual", "completo"};
            ImGui::SetNextItemWidth(160.0f);
            if (ImGui::Combo("##FiltroPeriodo", &filtroPeriodoIdx, periodos, IM_ARRAYSIZE(periodos)))
            {
                msgStatusFin[0] = '\0';
            }

            int idSelecionado = idsFiltro[filtroClienteIdx];
            std::string nichoSelecionado = tiposNegocio[filtroClienteIdx];

            bool ehAlimentacao = (nichoSelecionado == "Restaurante" || nichoSelecionado == "Lanchonete");
            const char *rotuloUnidade = ehAlimentacao ? "Mesa / Setor" : (nichoSelecionado == "Geral" ? "Unidade / Cadeira" : "Cadeira");
            const char *rotuloSemUnidade = ehAlimentacao ? "Balcao / Delivery" : "Balcao / Avulso";
            const char *rotuloPrincipal = ehAlimentacao ? "Pedidos / Pratos" : "Servicos";
            const char *tituloGraficoUnidade = ehAlimentacao
                                                   ? "Faturamento por Mesa / Setor (Azul: Pedidos | Ouro: Bebidas/Itens):"
                                                   : "Lucro por Cadeira / Unidade (Azul: Serv | Ouro: Prod):";

            // === AQUI ENTRA A FUNÇÃO ÚNICA (SUBSTITUI TODA A QUERY E OS LOOPS ANTIGOS) ===
            auto fin = consultarFinanceiroConsolidado(db, idSelecionado, filtroPeriodoIdx, -1, rotuloSemUnidade);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // --- CARDS DE INDICADORES ---
            ImGui::TextColored(ImVec4(0.4f, 0.9f, 1.0f, 1.0f), "%s: R$ %.2f", rotuloPrincipal, fin.totalServicos);
            ImGui::SameLine(220.0f);
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "Produtos / Extras: R$ %.2f", fin.totalProdutos);
            ImGui::SameLine(440.0f);
            ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.5f, 1.0f), "TOTAL: R$ %.2f", fin.faturamentoTotal);
            ImGui::SameLine(620.0f);
            ImGui::TextDisabled("(%d comandas | Ticket: R$ %.2f)", fin.totalComandas, fin.ticketMedio);

            ImGui::Spacing();

            // --- BOTAO CHAMANDO O PDF COM OS MESMOS DADOS ---
            if (ImGui::Button("Gerar Relatorio Executivo (PDF)", ImVec2(240, 32)))
            {
                DadosRelatorioExecutivo dadosRel = {
                    nomesCombo[filtroClienteIdx],
                    nomesSlug[filtroClienteIdx],
                    periodos[filtroPeriodoIdx],
                    periodosSlug[filtroPeriodoIdx],
                    fin.totalServicos,
                    fin.totalProdutos,
                    fin.faturamentoTotal,
                    fin.ticketMedio,
                    incluirExtratoCompleto,
                    fin.itensBrutos,
                    fin.comandas,
                    fin.resumoMensal,
                    fin.resumoUnidades};

                if (exportarRelatorioExecutivoHTML(dadosRel))
                {
                    snprintf(msgStatusFin, sizeof(msgStatusFin),
                             incluirExtratoCompleto ? "Relatorio completo aberto no navegador!" : "Relatorio executivo (resumido) aberto no navegador!");
                }
                else
                {
                    snprintf(msgStatusFin, sizeof(msgStatusFin), "Erro ao criar arquivo do relatorio!");
                }
            }

            ImGui::SameLine();
            ImGui::Checkbox("Incluir extrato completo de comandas", &incluirExtratoCompleto);

            if (strlen(msgStatusFin) > 0)
            {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.5f, 1.0f), "  %s", msgStatusFin);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // --- GRAFICOS LADO A LADO EM 2 COLUNAS ---
            if (!fin.resumoUnidades.empty() || !fin.resumoMensal.empty())
            {
                ImDrawList *drawList = ImGui::GetWindowDrawList();

                if (ImGui::BeginTable("LayoutGraficosFin", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchSame))
                {
                    ImGui::TableNextRow();

                    // COLUNA 1: FATURAMENTO POR UNIDADE (CADEIRA / MESA)
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextColored(ImVec4(0.75f, 0.55f, 1.0f, 1.0f), "%s", tituloGraficoUnidade);
                    ImGui::Spacing();

                    double maxValCad = 1.0;
                    for (const auto &rc : fin.resumoUnidades)
                        if ((rc.servicos + rc.produtos) > maxValCad)
                            maxValCad = (rc.servicos + rc.produtos);

                    for (const auto &rc : fin.resumoUnidades)
                    {
                        double totCad = rc.servicos + rc.produtos;
                        double pctCad = (fin.faturamentoTotal > 0.0) ? (totCad / fin.faturamentoTotal) * 100.0 : 0.0;

                        std::string nomeCurto = rc.nomeUnidade;
                        if (nomeCurto.size() > 16)
                            nomeCurto = nomeCurto.substr(0, 14) + "..";

                        ImGui::Text("%-16s", nomeCurto.c_str());
                        ImGui::SameLine(130.0f);

                        ImVec2 p = ImGui::GetCursorScreenPos();
                        float largMaxBarra = ImGui::GetContentRegionAvail().x - 165.0f;
                        if (largMaxBarra < 50.0f)
                            largMaxBarra = 50.0f;
                        float altBarra = 15.0f;

                        float largServ = (float)((rc.servicos / maxValCad) * largMaxBarra);
                        float largProd = (float)((rc.produtos / maxValCad) * largMaxBarra);

                        drawList->AddRectFilled(p, ImVec2(p.x + largMaxBarra, p.y + altBarra), IM_COL32(45, 55, 72, 200), 4.0f);
                        if (largServ > 1.0f)
                            drawList->AddRectFilled(p, ImVec2(p.x + largServ, p.y + altBarra), IM_COL32(56, 189, 248, 255), 3.0f);
                        if (largProd > 1.0f)
                            drawList->AddRectFilled(p, ImVec2(p.x + largServ + largProd, p.y + altBarra), IM_COL32(251, 191, 36, 255), 3.0f);

                        ImGui::Dummy(ImVec2(largMaxBarra + 6.0f, altBarra));
                        ImGui::SameLine();
                        ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.5f, 1.0f), "R$%.0f (%.0f%%)", totCad, pctCad);
                    }

                    // COLUNA 2: EVOLUCAO MENSAL
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "Evolucao Mensal (Azul: %s | Ouro: Prod):", rotuloPrincipal);
                    ImGui::Spacing();

                    double maxValMes = 1.0;
                    for (const auto &m : fin.resumoMensal)
                        if ((m.servicos + m.produtos) > maxValMes)
                            maxValMes = (m.servicos + m.produtos);

                    for (const auto &m : fin.resumoMensal)
                    {
                        ImGui::Text("%-8s", m.mesAno.c_str());
                        ImGui::SameLine();

                        ImVec2 p = ImGui::GetCursorScreenPos();
                        float largMaxBarra = ImGui::GetContentRegionAvail().x - 150.0f;
                        if (largMaxBarra < 50.0f)
                            largMaxBarra = 50.0f;
                        float altBarra = 15.0f;

                        float largServ = (float)((m.servicos / maxValMes) * largMaxBarra);
                        float largProd = (float)((m.produtos / maxValMes) * largMaxBarra);

                        drawList->AddRectFilled(p, ImVec2(p.x + largMaxBarra, p.y + altBarra), IM_COL32(45, 55, 72, 200), 4.0f);
                        if (largServ > 1.0f)
                            drawList->AddRectFilled(p, ImVec2(p.x + largServ, p.y + altBarra), IM_COL32(56, 189, 248, 255), 3.0f);
                        if (largProd > 1.0f)
                            drawList->AddRectFilled(p, ImVec2(p.x + largServ, p.y + altBarra), IM_COL32(251, 191, 36, 255), 3.0f);

                        ImGui::Dummy(ImVec2(largMaxBarra + 6.0f, altBarra));
                        ImGui::SameLine();
                        ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.5f, 1.0f), "R$%.0f (%d)", m.servicos + m.produtos, m.qtdComandas);
                    }

                    ImGui::EndTable();
                }
                ImGui::Spacing();
            }

            // --- TABELA AGRUPADA POR COMANDA ---
            ImGui::Text("Comandas Fechadas (passe o mouse nos itens para ver o detalhamento completo):");
            if (fin.comandas.empty())
            {
                ImGui::TextDisabled("Nenhuma comanda encontrada para este estabelecimento no periodo escolhido.");
            }
            else if (ImGui::BeginTable("TabelaComandasAdmin", 7, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp, ImVec2(0, -10)))
            {
                ImGui::TableSetupColumn("Comanda", ImGuiTableColumnFlags_WidthFixed, 60.0f);
                ImGui::TableSetupColumn("Estabelecimento", ImGuiTableColumnFlags_WidthFixed, 130.0f);
                ImGui::TableSetupColumn("Cliente", ImGuiTableColumnFlags_WidthFixed, 120.0f);
                ImGui::TableSetupColumn(rotuloUnidade, ImGuiTableColumnFlags_WidthFixed, 115.0f);
                ImGui::TableSetupColumn("Resumo da Comanda");
                ImGui::TableSetupColumn("Total Gasto", ImGuiTableColumnFlags_WidthFixed, 85.0f);
                ImGui::TableSetupColumn("Data/Hora", ImGuiTableColumnFlags_WidthFixed, 120.0f);
                ImGui::TableHeadersRow();

                for (const auto &cmd : fin.comandas)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextDisabled("#%d", cmd.numeroComanda);

                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "%s", cmd.estabelecimento.c_str());

                    ImGui::TableSetColumnIndex(2);
                    ImGui::Text("%s", cmd.cliente.c_str());

                    ImGui::TableSetColumnIndex(3);
                    if (cmd.unidade == rotuloSemUnidade)
                        ImGui::TextDisabled("%s", cmd.unidade.c_str());
                    else
                        ImGui::TextColored(ImVec4(0.75f, 0.55f, 1.0f, 1.0f), "%s", cmd.unidade.c_str());

                    ImGui::TableSetColumnIndex(4);
                    std::string resumoItens = std::to_string(cmd.itensDetalhados.size()) +
                                              (cmd.itensDetalhados.size() == 1 ? " item: " : " itens: ");
                    for (size_t k = 0; k < cmd.itensDetalhados.size(); k++)
                    {
                        if (k > 0)
                            resumoItens += " + ";
                        resumoItens += cmd.itensDetalhados[k];
                    }
                    ImGui::Text("%s", resumoItens.c_str());
                    if (ImGui::IsItemHovered() && cmd.itensDetalhados.size() > 1)
                    {
                        ImGui::BeginTooltip();
                        ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "Comanda #%d [%s] - %s (%s)", cmd.numeroComanda, cmd.estabelecimento.c_str(), cmd.cliente.c_str(), cmd.unidade.c_str());
                        ImGui::Separator();
                        for (const auto &it : cmd.itensDetalhados)
                            ImGui::BulletText("%s", it.c_str());
                        ImGui::EndTooltip();
                    }

                    ImGui::TableSetColumnIndex(5);
                    ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.5f, 1.0f), "R$ %.2f", cmd.valorTotal);

                    ImGui::TableSetColumnIndex(6);
                    ImGui::Text("%s", cmd.dataHora.c_str());
                }
                ImGui::EndTable();
            }

            ImGui::EndTabItem();
        }
        // =================================================================
        // ABA 4: MANUTENÇÃO, ASSINATURA & EXCLUSÃO
        // =================================================================
        if (ImGui::BeginTabItem("Manutencao & Exclusao"))
        {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "Controle de Assinatura / Bloqueio de Conta");
            ImGui::Separator();
            ImGui::Spacing();

            static char buscaStatusCliente[64] = "";
            static char dataVencimentoInput[32] = "";
            static char motivoBloqueioInput[160] = "Assinatura vencida. Entre em contato para reativar seu acesso.";
            static char feedbackStatus[160] = "";
            static ImVec4 corFeedbackStatus = ImVec4(0.3f, 1.0f, 0.5f, 1.0f);

            ImGui::TextDisabled("Clientes cadastrados (clique em 'Selecionar' para gerenciar):");
            if (ImGui::BeginTable("TabelaStatusClientes", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 165)))
            {
                ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 38.0f);
                ImGui::TableSetupColumn("Estabelecimento", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Login", ImGuiTableColumnFlags_WidthFixed, 120.0f);
                ImGui::TableSetupColumn("Cadastro / Venc.", ImGuiTableColumnFlags_WidthFixed, 165.0f);
                ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 85.0f);
                ImGui::TableSetupColumn("Acao", ImGuiTableColumnFlags_WidthFixed, 85.0f);
                ImGui::TableHeadersRow();

                std::vector<DadosClienteCRM> listaClientes = obterListaClientes();
                for (const auto &cli : listaClientes)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", cli.id);

                    ImGui::TableNextColumn();
                    ImGui::Text("%s", cli.nomeExibicao.c_str());

                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%s", cli.username.c_str());

                    ImGui::TableNextColumn();
                    if (!cli.dataVencimento.empty())
                    {
                        ImGui::Text("%s | V:%s", cli.dataCadastro.c_str(), cli.dataVencimento.c_str());
                    }
                    else
                    {
                        ImGui::Text("%s", cli.dataCadastro.c_str());
                    }

                    ImGui::TableNextColumn();
                    std::string st = obterStatusContaUsuario(cli.id);
                    if (st == "ATIVO")
                    {
                        ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.5f, 1.0f), "ATIVO");
                    }
                    else if (st == "PAUSADO")
                    {
                        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f), "PAUSADO");
                    }
                    else
                    {
                        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", st.c_str());
                    }

                    ImGui::TableNextColumn();
                    std::string btnLabel = "Selecionar##" + std::to_string(cli.id);
                    if (ImGui::SmallButton(btnLabel.c_str()))
                    {
                        snprintf(buscaStatusCliente, sizeof(buscaStatusCliente), "%s", cli.username.c_str());
                        snprintf(dataVencimentoInput, sizeof(dataVencimentoInput), "%s", cli.dataVencimento.c_str());
                    }
                }
                ImGui::EndTable();
            }

            ImGui::Spacing();
            ImGui::SetNextItemWidth(220.0f);
            ImGui::InputText("Login ou ID##status", buscaStatusCliente, IM_ARRAYSIZE(buscaStatusCliente));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(140.0f);
            ImGui::InputText("Vencimento (DD/MM/AAAA)", dataVencimentoInput, IM_ARRAYSIZE(dataVencimentoInput));

            ImGui::SetNextItemWidth(480.0f);
            ImGui::InputText("Motivo / Aviso na Tela", motivoBloqueioInput, IM_ARRAYSIZE(motivoBloqueioInput));

            auto resolverIdCliente = [](const char *entrada) -> int
            {
                if (!entrada || strlen(entrada) == 0)
                    return -1;
                bool apenasNumeros = true;
                for (size_t i = 0; entrada[i] != '\0'; i++)
                {
                    if (!isdigit(static_cast<unsigned char>(entrada[i])))
                    {
                        apenasNumeros = false;
                        break;
                    }
                }
                if (apenasNumeros)
                    return atoi(entrada);
                return obterIdUsuarioPorUsername(entrada);
            };

            ImGui::Spacing();

            // Botão 1: PAUSAR CONTA
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.45f, 0.05f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.88f, 0.55f, 0.10f, 1.0f));
            if (ImGui::Button("Pausar Conta", ImVec2(140, 32)))
            {
                int idAlvo = resolverIdCliente(buscaStatusCliente);
                if (idAlvo > 0 && alterarStatusContaUsuario(idAlvo, "PAUSADO", motivoBloqueioInput, dataVencimentoInput))
                {
                    snprintf(feedbackStatus, sizeof(feedbackStatus), "Conta (%s) PAUSADA com sucesso!", buscaStatusCliente);
                    corFeedbackStatus = ImVec4(1.0f, 0.75f, 0.2f, 1.0f);
                }
                else
                {
                    snprintf(feedbackStatus, sizeof(feedbackStatus), "Cliente nao encontrado no banco.");
                    corFeedbackStatus = ImVec4(1.0f, 0.35f, 0.35f, 1.0f);
                }
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();

            // Botão 2: BLOQUEAR CONTA
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.15f, 0.15f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.90f, 0.22f, 0.22f, 1.0f));
            if (ImGui::Button("Bloquear Conta", ImVec2(140, 32)))
            {
                int idAlvo = resolverIdCliente(buscaStatusCliente);
                if (idAlvo > 0 && alterarStatusContaUsuario(idAlvo, "BLOQUEADO", motivoBloqueioInput, dataVencimentoInput))
                {
                    snprintf(feedbackStatus, sizeof(feedbackStatus), "Conta (%s) BLOQUEADA com sucesso!", buscaStatusCliente);
                    corFeedbackStatus = ImVec4(1.0f, 0.4f, 0.4f, 1.0f);
                }
                else
                {
                    snprintf(feedbackStatus, sizeof(feedbackStatus), "Cliente nao encontrado no banco.");
                    corFeedbackStatus = ImVec4(1.0f, 0.35f, 0.35f, 1.0f);
                }
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();

            // Botão 3: REATIVAR CONTA
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.58f, 0.28f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.70f, 0.35f, 1.0f));
            if (ImGui::Button("Reativar (Ativo)", ImVec2(150, 32)))
            {
                int idAlvo = resolverIdCliente(buscaStatusCliente);
                if (idAlvo > 0 && alterarStatusContaUsuario(idAlvo, "ATIVO", "", dataVencimentoInput))
                {
                    snprintf(feedbackStatus, sizeof(feedbackStatus), "Conta (%s) REATIVADA! Acesso liberado.", buscaStatusCliente);
                    corFeedbackStatus = ImVec4(0.3f, 1.0f, 0.5f, 1.0f);
                }
                else
                {
                    snprintf(feedbackStatus, sizeof(feedbackStatus), "Cliente nao encontrado no banco.");
                    corFeedbackStatus = ImVec4(1.0f, 0.35f, 0.35f, 1.0f);
                }
            }
            ImGui::PopStyleColor(2);

            if (strlen(feedbackStatus) > 0)
            {
                ImGui::Spacing();
                ImGui::TextColored(corFeedbackStatus, "%s", feedbackStatus);
            }

            ImGui::Spacing();
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Area de Exclusao de Cadastros");
            ImGui::Separator();
            ImGui::Spacing();

            static char buscaCliente[64] = "";
            ImGui::SetNextItemWidth(280.0f);
            ImGui::InputText("ID ou Login do Cliente##excluir", buscaCliente, IM_ARRAYSIZE(buscaCliente));
            ImGui::SameLine();
            if (ImGui::Button("Excluir Registro", ImVec2(150, 0)))
            {
                // Ponto de gancho para exclusao segura no banco.cpp
            }

            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }
    ImGui::EndChild();
}