#include <iostream>
#include <string>
#include <vector>
#include <ctime>
#include <iomanip>
#include <sstream>
#include "banco.h"
#include "sqlite3.h"
#include <cstring>
#include <algorithm>
#include <cstdio>

using namespace std;
sqlite3 *db = nullptr; // Aqui ela nasce de verdade

string ObterDataeHora()
{
    time_t agora = time(0);
    tm *dataHora = localtime(&agora);

    stringstream ss;
    ss << setfill('0') << setw(2) << dataHora->tm_mday << "/"
       << setfill('0') << setw(2) << (dataHora->tm_mon + 1) << "/"
       << (dataHora->tm_year + 1900) << " "
       << setfill('0') << setw(2) << dataHora->tm_hour << ":"
       << setfill('0') << setw(2) << dataHora->tm_min;

    return ss.str();
}

// --- Suporte a migracao de schema (multi-empresa) ---
// Verifica se uma coluna ja existe numa tabela (evita erro ao rodar ALTER TABLE de novo)

static bool colunaExiste(sqlite3 *conexao, const string &tabela, const string &coluna)
{
    bool existe = false;
    string sql = "PRAGMA table_info(" + tabela + ");";
    sqlite3_stmt *stmt = nullptr;

    if (sqlite3_prepare_v2(conexao, sql.c_str(), -1, &stmt, NULL) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            const unsigned char *nomeCol = sqlite3_column_text(stmt, 1); // coluna 1 = "name"
            if (nomeCol && coluna == reinterpret_cast<const char *>(nomeCol))
            {
                existe = true;
                break;
            }
        }
        sqlite3_finalize(stmt);
    }
    return existe;
}

// Garante que a tabela tenha a coluna usuario_id, adicionando se necessario
void garantirColunaUsuarioId(sqlite3 *conexao, const string &tabela)
{
    if (!colunaExiste(conexao, tabela, "usuario_id"))
    {
        string sqlAlter = "ALTER TABLE " + tabela + " ADD COLUMN usuario_id INTEGER REFERENCES usuarios(id);";
        char *erroMsg = nullptr;
        sqlite3_exec(conexao, sqlAlter.c_str(), NULL, 0, &erroMsg);
        if (erroMsg)
        {
            sqlite3_free(erroMsg);
        }
    }
}

bool autenticarUsuarioCompleto(std::string username, std::string senha, std::string &cargoRetorno, std::string &nomeExibicaoRetorno)
{
    cargoRetorno.clear();
    nomeExibicaoRetorno.clear();

    if (!db || username.empty() || senha.empty())
        return false;

    sqlite3_stmt *stmt = nullptr;
    const char *sql = "SELECT COALESCE(tipo, 'CLIENTE'), COALESCE(NULLIF(TRIM(nome_exibicao), ''), username) "
                      "FROM usuarios WHERE username = ? AND senha = ? LIMIT 1;";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return false;

    sqlite3_bind_text(stmt, 1, username.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, senha.c_str(), -1, SQLITE_TRANSIENT);

    bool logado = false;
    if (sqlite3_step(stmt) == SQLITE_ROW)
    {
        const char *cargoDb = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        const char *nomeDb = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));

        cargoRetorno = cargoDb ? cargoDb : "CLIENTE";
        nomeExibicaoRetorno = nomeDb ? nomeDb : username;
        logado = true;
    }

    sqlite3_finalize(stmt);
    return logado;
}

bool cadastrarNovoUsuario(std::string usuario, std::string senha, std::string tipo,
                          std::string nomeExibicao, std::string tipoNegocio, std::string cpf,
                          std::string nomePosto, std::string nomeProfissional)
{
    if (!db || usuario.empty() || senha.empty())
        return false;

    if (tipo.empty())
        tipo = "CLIENTE";
    if (nomeExibicao.empty())
        nomeExibicao = usuario;
    if (tipoNegocio.empty())
        tipoNegocio = "Geral";
    if (nomePosto.empty())
        nomePosto = "Estacao";
    if (nomeProfissional.empty())
        nomeProfissional = "Profissional";

    sqlite3_stmt *stmt = nullptr;
    const char *sql = "INSERT INTO usuarios (username, senha, tipo, nome_exibicao, tipo_negocio, cpf, nome_posto, nome_profissional) "
                      "VALUES (?, ?, ?, ?, ?, ?, ?, ?);";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return false;

    sqlite3_bind_text(stmt, 1, usuario.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, senha.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, tipo.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, nomeExibicao.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, tipoNegocio.c_str(), -1, SQLITE_TRANSIENT);

    if (cpf.empty())
        sqlite3_bind_null(stmt, 6);
    else
        sqlite3_bind_text(stmt, 6, cpf.c_str(), -1, SQLITE_TRANSIENT);

    sqlite3_bind_text(stmt, 7, nomePosto.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 8, nomeProfissional.c_str(), -1, SQLITE_TRANSIENT);

    bool sucesso = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return sucesso;
}

// Helper interno para executar comandos DDL/SQL com segurança e liberar erroMsg
static bool executarSQLSeguro(sqlite3 *conexao, const std::string &sql, const char *contexto = "")
{
    char *erroMsg = nullptr;
    int rc = sqlite3_exec(conexao, sql.c_str(), nullptr, nullptr, &erroMsg);
    if (rc != SQLITE_OK)
    {
        if (contexto && strlen(contexto) > 0)
            std::cerr << "[SQLite][" << contexto << "] " << (erroMsg ? erroMsg : "Erro desconhecido") << "\n";
        if (erroMsg)
            sqlite3_free(erroMsg);
        return false;
    }
    return true;
}

void inicializarBanco()
{
    if (sqlite3_open("crm.db", &db) != SQLITE_OK)
    {
        std::cerr << "[ERRO FATAL] Nao foi possivel abrir crm.db!\n";
        return;
    }

    // 1. CONFIGURAÇÕES DE INTEGRIDADE E CONCORRÊNCIA DO SQLITE
    executarSQLSeguro(db, "PRAGMA foreign_keys = ON;", "PRAGMA FK");
    executarSQLSeguro(db, "PRAGMA journal_mode = WAL;", "PRAGMA WAL");
    executarSQLSeguro(db, "PRAGMA busy_timeout = 3000;", "PRAGMA Timeout");

    // 2. TABELAS BASE DO SISTEMA (JÁ COM ISOLAMENTO MULTI-TENANT E CASCADE)

    // Usuários (Donos de estabelecimentos / Administradores)
    const std::string sqlUsuarios =
        "CREATE TABLE IF NOT EXISTS usuarios ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "username TEXT NOT NULL UNIQUE, "
        "senha TEXT NOT NULL, "
        "tipo TEXT NOT NULL DEFAULT 'CLIENTE', "
        "nome_exibicao TEXT, "
        "tipo_negocio TEXT DEFAULT 'Geral', "
        "cpf TEXT UNIQUE, "
        "tema_id INTEGER DEFAULT 0, "
        "nome_posto TEXT DEFAULT 'Estacao', "
        "nome_profissional TEXT DEFAULT 'Profissional');";

    // Carteira de Clientes (Isolada por usuario_id)
    const std::string sqlClientes =
        "CREATE TABLE IF NOT EXISTS clientes ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "usuario_id INTEGER NOT NULL DEFAULT 0, "
        "cpf TEXT NOT NULL, "
        "nome TEXT NOT NULL, "
        "email TEXT NOT NULL, "
        "telefone TEXT NOT NULL, "
        "UNIQUE(usuario_id, cpf), "
        "FOREIGN KEY(usuario_id) REFERENCES usuarios(id) ON DELETE CASCADE);";

    // Catálogo de Produtos e Serviços (Isolado por usuario_id)
    const std::string sqlProdutos =
        "CREATE TABLE IF NOT EXISTS produtos_servicos ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "usuario_id INTEGER NOT NULL DEFAULT 0, "
        "nome TEXT NOT NULL, "
        "descricao TEXT, "
        "tipo TEXT CHECK(tipo IN ('produto', 'servico')) NOT NULL, "
        "sku TEXT, "
        "preco_custo REAL NOT NULL, "
        "preco_venda REAL NOT NULL, "
        "estoque_atual INTEGER DEFAULT 0, "
        "estoque_minimo INTEGER DEFAULT 0, "
        "ativo INTEGER CHECK(ativo IN (0, 1)) DEFAULT 1, "
        "FOREIGN KEY(usuario_id) REFERENCES usuarios(id) ON DELETE CASCADE);";

    // Unidades / Profissionais / Cadeiras / Mesas (Isolado por usuario_id)
    const std::string sqlBarbeiros =
        "CREATE TABLE IF NOT EXISTS barbeiros ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "usuario_id INTEGER NOT NULL DEFAULT 0, "
        "nome TEXT NOT NULL, "
        "foto_path TEXT DEFAULT '', "
        "ativo INTEGER DEFAULT 1, "
        "status_atendimento TEXT DEFAULT 'Livre', "
        "FOREIGN KEY(usuario_id) REFERENCES usuarios(id) ON DELETE CASCADE);";

    // Agendamentos / Reservas (Isolado por usuario_id)
    const std::string sqlAgendamentos =
        "CREATE TABLE IF NOT EXISTS agendamentos ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "usuario_id INTEGER NOT NULL DEFAULT 0, "
        "barbeiro_id INTEGER, "
        "cliente_nome TEXT NOT NULL, "
        "servico TEXT NOT NULL, "
        "valor REAL DEFAULT 0.0, "
        "data_hora TEXT NOT NULL, "
        "FOREIGN KEY(usuario_id) REFERENCES usuarios(id) ON DELETE CASCADE, "
        "FOREIGN KEY(barbeiro_id) REFERENCES barbeiros(id) ON DELETE SET NULL);";

    // Histórico Financeiro / Comandas Fechadas (Isolado por usuario_id)
    const std::string sqlHistorico =
        "CREATE TABLE IF NOT EXISTS faturamento_historico ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "usuario_id INTEGER NOT NULL DEFAULT 0, "
        "barbeiro_id INTEGER, "
        "cliente TEXT, "
        "servico TEXT, "
        "valor REAL DEFAULT 0.0, "
        "data TEXT, "
        "tipo TEXT DEFAULT 'Servico', "
        "FOREIGN KEY(usuario_id) REFERENCES usuarios(id) ON DELETE CASCADE);";

    // Configurações de Pix por Estabelecimento
    const std::string sqlPix =
        "CREATE TABLE IF NOT EXISTS configuracoes_pix ("
        "usuario_id INTEGER PRIMARY KEY, "
        "tipo_chave TEXT NOT NULL, "
        "chave_pix TEXT NOT NULL, "
        "caminho_qrcode TEXT DEFAULT '', "
        "FOREIGN KEY(usuario_id) REFERENCES usuarios(id) ON DELETE CASCADE);";

    executarSQLSeguro(db, sqlUsuarios, "Tabela usuarios");
    executarSQLSeguro(db, sqlClientes, "Tabela clientes");
    executarSQLSeguro(db, sqlProdutos, "Tabela produtos_servicos");
    executarSQLSeguro(db, sqlBarbeiros, "Tabela barbeiros");
    executarSQLSeguro(db, sqlAgendamentos, "Tabela agendamentos");
    executarSQLSeguro(db, sqlHistorico, "Tabela faturamento_historico");
    executarSQLSeguro(db, sqlPix, "Tabela configuracoes_pix");

    // 3. MIGRAÇÕES SEGURAS PARA BANCOS ANTIGOS (crm.db já existente)
    garantirColunaUsuarioId(db, "clientes");
    garantirColunaUsuarioId(db, "produtos_servicos");
    garantirColunaUsuarioId(db, "barbeiros");
    garantirColunaUsuarioId(db, "agendamentos");
    garantirColunaUsuarioId(db, "faturamento_historico");
    garantirColunaStatusAtendimento(db);

    if (!colunaExiste(db, "usuarios", "tema_id"))
        executarSQLSeguro(db, "ALTER TABLE usuarios ADD COLUMN tema_id INTEGER DEFAULT 0;", "Migracao tema_id");

    if (!colunaExiste(db, "usuarios", "nome_posto"))
        executarSQLSeguro(db, "ALTER TABLE usuarios ADD COLUMN nome_posto TEXT DEFAULT 'Estacao';", "Migracao nome_posto");

    if (!colunaExiste(db, "usuarios", "nome_profissional"))
        executarSQLSeguro(db, "ALTER TABLE usuarios ADD COLUMN nome_profissional TEXT DEFAULT 'Profissional';", "Migracao nome_profissional");

    if (!colunaExiste(db, "configuracoes_pix", "caminho_qrcode"))
        executarSQLSeguro(db, "ALTER TABLE configuracoes_pix ADD COLUMN caminho_qrcode TEXT DEFAULT '';", "Migracao Pix QR");

    if (!colunaExiste(db, "barbeiros", "foto_path"))
        executarSQLSeguro(db, "ALTER TABLE barbeiros ADD COLUMN foto_path TEXT DEFAULT '';", "Migracao foto_path");

    if (!colunaExiste(db, "faturamento_historico", "tipo"))
    {
        executarSQLSeguro(db, "ALTER TABLE faturamento_historico ADD COLUMN tipo TEXT DEFAULT 'Servico';", "Migracao tipo faturamento");
        executarSQLSeguro(db, "UPDATE faturamento_historico SET tipo = 'Produto' WHERE LOWER(servico) LIKE '%[produto]%' OR LOWER(servico) LIKE '%estoque%';", "Classifica produtos antigos");
    }
    // Garante colunas de controle de assinatura na tabela usuarios
    if (!colunaExiste(db, "usuarios", "status_conta"))
    {
        executarSQLSeguro(db, "ALTER TABLE usuarios ADD COLUMN status_conta TEXT DEFAULT 'ATIVO';", "add_status_conta");
    }
    if (!colunaExiste(db, "usuarios", "motivo_bloqueio"))
    {
        executarSQLSeguro(db, "ALTER TABLE usuarios ADD COLUMN motivo_bloqueio TEXT DEFAULT '';", "add_motivo_bloqueio");
    }

    // 4. ÍNDICES DE PERFORMANCE (Executados após garantir todas as colunas)
    const std::string sqlIndices =
        "CREATE INDEX IF NOT EXISTS idx_clientes_usuario ON clientes(usuario_id);"
        "CREATE INDEX IF NOT EXISTS idx_agendamentos_usuario ON agendamentos(usuario_id);"
        "CREATE INDEX IF NOT EXISTS idx_produtos_usuario ON produtos_servicos(usuario_id);"
        "CREATE INDEX IF NOT EXISTS idx_barbeiros_usuario ON barbeiros(usuario_id);"
        "CREATE INDEX IF NOT EXISTS idx_historico_usuario ON faturamento_historico(usuario_id);";

    executarSQLSeguro(db, sqlIndices, "Indices");

    // 5. SEED DO ADMINISTRADOR GLOBAL (Apenas se ainda não existir)
    const std::string sqlAdminSeed =
        "INSERT INTO usuarios (username, senha, tipo, nome_exibicao, tipo_negocio) "
        "SELECT 'admin', '123', 'ADMIN', 'Dev - José', 'Sistema' "
        "WHERE NOT EXISTS (SELECT 1 FROM usuarios WHERE username = 'admin');";

    executarSQLSeguro(db, sqlAdminSeed, "Seed Admin");
}

void fecharBanco()
{
    if (db != nullptr)
    {
        sqlite3_exec(db, "PRAGMA wal_checkpoint(TRUNCATE);", nullptr, nullptr, nullptr);
        sqlite3_close(db);
        db = nullptr;
    }
}

ResultadoFinanceiroConsolidado consultarFinanceiroConsolidado(
    int usuarioId,
    int periodoIdx,
    int unidadeId,
    const std::string &rotuloSemUnidade)
{
    sqlite3 *dbConn = db;
    ResultadoFinanceiroConsolidado res;
    if (!dbConn)
        return res;

    // 1. ISOLAMENTO ESTRITO MULTI-TENANT E POR UNIDADE (CADEIRA/MESA)
    std::string filtroEstab = " AND f.usuario_id > 0";
    if (usuarioId > 0)
        filtroEstab = " AND f.usuario_id = " + std::to_string(usuarioId);

    std::string filtroUnidade = "";
    if (unidadeId == 0)
        filtroUnidade = " AND COALESCE(f.barbeiro_id, 0) <= 0";
    else if (unidadeId > 0)
        filtroUnidade = " AND f.barbeiro_id = " + std::to_string(unidadeId);

    // 2. FILTRO DE PERÍODO PADRONIZADO (HORA LOCAL)
    std::string filtroData = "";
    if (periodoIdx == 0)
        filtroData = " AND substr(f.data, 1, 10) = date('now', 'localtime')";
    else if (periodoIdx == 1)
        filtroData = " AND substr(f.data, 1, 7) = strftime('%Y-%m', 'now', 'localtime')";
    else if (periodoIdx == 2)
        filtroData = " AND substr(f.data, 1, 4) = strftime('%Y', 'now', 'localtime')";

    // 3. FONTE ÚNICA DA VERDADE (faturamento_historico)
    std::string sql =
        "SELECT f.id, "
        "  COALESCE(u.nome_exibicao, 'Conta #' || f.usuario_id) AS estab, "
        "  CASE WHEN LOWER(COALESCE(f.tipo, '')) = 'produto' "
        "         OR LOWER(COALESCE(f.servico, '')) LIKE '%[produto]%' "
        "         OR LOWER(COALESCE(f.servico, '')) LIKE '%estoque%' "
        "       THEN 'Produto' ELSE 'Servico' END AS categoria, "
        "  COALESCE(f.cliente, 'Consumidor') AS cliente, "
        "  COALESCE(f.servico, '') AS descricao, "
        "  COALESCE(f.valor, 0.0) AS valor, "
        "  COALESCE(f.data, '') AS data_reg, "
        "  COALESCE(NULLIF(TRIM(b.nome), ''), '" +
        rotuloSemUnidade + "') AS unidade "
                           "FROM faturamento_historico f "
                           "INNER JOIN usuarios u ON f.usuario_id = u.id "
                           "LEFT JOIN barbeiros b ON f.barbeiro_id = b.id AND b.usuario_id = f.usuario_id "
                           "WHERE COALESCE(f.valor, 0.0) > 0 AND COALESCE(f.valor, 0.0) < 100000.0 "
                           "  AND (COALESCE(f.barbeiro_id, 0) <= 0 OR b.id IS NOT NULL)" +
        filtroEstab + filtroUnidade + filtroData +
        " ORDER BY f.data DESC, f.id DESC;";

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(dbConn, sql.c_str(), -1, &stmt, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            ItemFinanceiroBruto r;
            r.id = sqlite3_column_int(stmt, 0);
            const char *estTxt = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
            const char *catTxt = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2));
            const char *cliTxt = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 3));
            const char *desTxt = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 4));
            r.valor = sqlite3_column_double(stmt, 5);
            const char *datTxt = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 6));
            const char *uniTxt = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 7));

            r.estabelecimento = estTxt ? estTxt : "";
            r.categoria = catTxt ? catTxt : "Servico";
            r.cliente = cliTxt ? cliTxt : "Consumidor";
            r.descricao = desTxt ? desTxt : "";
            r.data = datTxt ? datTxt : "";
            r.unidade = (uniTxt && strlen(uniTxt) > 0) ? uniTxt : rotuloSemUnidade;

            if (r.descricao.rfind("[Produto] ", 0) == 0)
                r.descricao = r.descricao.substr(10);

            if (r.categoria == "Produto")
                res.totalProdutos += r.valor;
            else
                res.totalServicos += r.valor;

            res.itensBrutos.push_back(r);
        }
        sqlite3_finalize(stmt);
    }

    // 4. AGRUPA ITENS DA MESMA COMANDA (MESMO ESTABELECIMENTO E TIMESTAMP)
    for (const auto &item : res.itensBrutos)
    {
        std::string chaveTempo = (item.data.size() >= 19) ? item.data.substr(0, 19) : item.data;
        bool ehBalcao = (item.cliente == "Venda Balcao" || item.cliente == "Venda Direta" || item.cliente == "Consumidor" || item.cliente.empty());

        int idxExistente = -1;
        if (chaveTempo.size() >= 16)
        {
            for (int i = 0; i < (int)res.comandas.size(); i++)
            {
                if (res.comandas[i].estabelecimento == item.estabelecimento && res.comandas[i].dataHora == chaveTempo)
                {
                    idxExistente = i;
                    break;
                }
            }
        }

        char linhaItemFmt[256];
        snprintf(linhaItemFmt, sizeof(linhaItemFmt), "%s (R$ %.2f)", item.descricao.c_str(), item.valor);

        if (idxExistente != -1)
        {
            ComandaConsolidada &cmd = res.comandas[idxExistente];
            cmd.itensDetalhados.push_back(linhaItemFmt);
            cmd.valorTotal += item.valor;
            if (item.categoria == "Produto")
                cmd.totalProdutos += item.valor;
            else
                cmd.totalServicos += item.valor;

            if (cmd.unidade == rotuloSemUnidade && item.unidade != rotuloSemUnidade)
                cmd.unidade = item.unidade;

            if ((cmd.cliente == "Cliente Balcao" || cmd.cliente == "Consumidor") && !ehBalcao)
            {
                cmd.cliente = item.cliente;
                cmd.origem = "Atendimento + Consumo";
            }
            else if (cmd.totalServicos > 0.0 && cmd.totalProdutos > 0.0)
            {
                cmd.origem = "Atendimento + Consumo";
            }
        }
        else
        {
            ComandaConsolidada nova;
            nova.estabelecimento = item.estabelecimento;
            nova.dataHora = chaveTempo;
            nova.cliente = ehBalcao ? "Cliente Balcao" : item.cliente;
            nova.unidade = item.unidade;
            nova.itensDetalhados.push_back(linhaItemFmt);
            nova.valorTotal = item.valor;

            if (item.categoria == "Produto")
            {
                nova.totalProdutos = item.valor;
                nova.origem = "Venda Balcao";
            }
            else
            {
                nova.totalServicos = item.valor;
                if (nova.cliente.find("encaixe") != std::string::npos || nova.cliente.find("Encaixe") != std::string::npos)
                    nova.origem = "Encaixe Rapido";
                else
                    nova.origem = "Atendimento";
            }
            res.comandas.push_back(nova);
        }
    }

    // 5. CALCULA TOTAIS, TICKET MÉDIO, EVOLUÇÃO MENSAL E RANKING POR UNIDADE
    res.totalComandas = (int)res.comandas.size();
    for (int i = 0; i < res.totalComandas; i++)
    {
        res.comandas[i].numeroComanda = res.totalComandas - i;

        std::string chaveMes = (res.comandas[i].dataHora.size() >= 7) ? res.comandas[i].dataHora.substr(0, 7) : "Sem Data";
        bool achouMes = false;
        for (auto &m : res.resumoMensal)
        {
            if (m.mesAno == chaveMes)
            {
                m.servicos += res.comandas[i].totalServicos;
                m.produtos += res.comandas[i].totalProdutos;
                m.qtdComandas++;
                achouMes = true;
                break;
            }
        }
        if (!achouMes)
            res.resumoMensal.push_back({chaveMes, res.comandas[i].totalServicos, res.comandas[i].totalProdutos, 1});

        bool achouUni = false;
        for (auto &ru : res.resumoUnidades)
        {
            if (ru.nomeUnidade == res.comandas[i].unidade)
            {
                ru.servicos += res.comandas[i].totalServicos;
                ru.produtos += res.comandas[i].totalProdutos;
                ru.qtdComandas++;
                achouUni = true;
                break;
            }
        }
        if (!achouUni)
            res.resumoUnidades.push_back({res.comandas[i].unidade, res.comandas[i].totalServicos, res.comandas[i].totalProdutos, 1});
    }

    std::sort(res.resumoUnidades.begin(), res.resumoUnidades.end(), [](const ResumoUnidadeNegocio &a, const ResumoUnidadeNegocio &b)
              { return (a.servicos + a.produtos) > (b.servicos + b.produtos); });

    res.faturamentoTotal = res.totalServicos + res.totalProdutos;
    res.ticketMedio = (res.totalComandas > 0) ? (res.faturamentoTotal / res.totalComandas) : 0.0;

    return res;
}

void salvarConfiguracaoPix(int usuarioId, const std::string &chavePix, const std::string &nomeTitular, const std::string &caminhoQrCode)
{
    if (!db || usuarioId <= 0)
        return;

    std::string titularSeguro = nomeTitular.empty() ? "Titular" : nomeTitular;

    const char *sql = "INSERT OR REPLACE INTO configuracoes_pix (usuario_id, chave_pix, tipo_chave, caminho_qrcode) "
                      "VALUES (?, ?, ?, ?);";
    sqlite3_stmt *stmt = nullptr;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, usuarioId);
        sqlite3_bind_text(stmt, 2, chavePix.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, titularSeguro.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, caminhoQrCode.c_str(), -1, SQLITE_TRANSIENT);

        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void carregarConfiguracaoPix(int usuarioId, char *outChave, size_t sizeChave, char *outTitular, size_t sizeTitular, char *outCaminhoQr, size_t sizeCaminhoQr)
{
    if (outChave && sizeChave > 0)
        outChave[0] = '\0';
    if (outTitular && sizeTitular > 0)
        outTitular[0] = '\0';
    if (outCaminhoQr && sizeCaminhoQr > 0)
        outCaminhoQr[0] = '\0';

    if (!db || usuarioId <= 0)
        return;

    const char *sql = "SELECT chave_pix, tipo_chave, caminho_qrcode FROM configuracoes_pix WHERE usuario_id = ? LIMIT 1;";
    sqlite3_stmt *stmt = nullptr;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, usuarioId);

        if (sqlite3_step(stmt) == SQLITE_ROW)
        {
            const char *chave = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
            const char *titular = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
            const char *caminhoQr = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2));

            if (chave && outChave && sizeChave > 0)
            {
                strncpy(outChave, chave, sizeChave - 1);
                outChave[sizeChave - 1] = '\0';
            }
            if (titular && outTitular && sizeTitular > 0)
            {
                strncpy(outTitular, titular, sizeTitular - 1);
                outTitular[sizeTitular - 1] = '\0';
            }
            if (caminhoQr && outCaminhoQr && sizeCaminhoQr > 0)
            {
                strncpy(outCaminhoQr, caminhoQr, sizeCaminhoQr - 1);
                outCaminhoQr[sizeCaminhoQr - 1] = '\0';
            }
        }
        sqlite3_finalize(stmt);
    }
}
// Função para garantir que a coluna existe em tabelas antigas
void garantirColunaStatusAtendimento(sqlite3 *db)
{
    char *erroMsg = nullptr;
    // O tipo TEXT já aceita qualquer string ("Livre", "Ocupado", "Atrasado"),
    // então a estrutura atual do banco suporta o novo status sem alterações complexas.
    std::string sqlCheck = "ALTER TABLE barbeiros ADD COLUMN status_atendimento TEXT DEFAULT 'Livre';";

    sqlite3_exec(db, sqlCheck.c_str(), NULL, 0, &erroMsg);
    if (erroMsg)
    {
        // Se a coluna já existir, o SQLite retorna erro, o que é esperado e seguro ignorar.
        sqlite3_free(erroMsg);
    }
}
// Retorna o id do usuario a partir do username (usar logo apos o login dar certo,
// ja que autenticarUsuarioCompleto nao retorna o id para nao quebrar quem ja usa ela)
void alternarStatusAtendimento(int barbeiroId)
{
    if (!db || barbeiroId <= 0)
        return;

    const char *sql =
        "UPDATE barbeiros "
        "SET status_atendimento = CASE WHEN COALESCE(status_atendimento, 'Livre') = 'Livre' "
        "                              THEN 'Em Atendimento' ELSE 'Livre' END "
        "WHERE id = ?;";

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, barbeiroId);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

bool inserirProdutoBanco(int usuario_id, const char *nome, float custo, float venda, int estoque)
{
    if (!db || usuario_id <= 0 || !nome || strlen(nome) == 0)
        return false;

    const char *sql =
        "INSERT INTO produtos_servicos (usuario_id, nome, tipo, preco_custo, preco_venda, estoque_atual, ativo) "
        "VALUES (?, ?, 'produto', ?, ?, ?, 1);";

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return false;

    sqlite3_bind_int(stmt, 1, usuario_id);
    sqlite3_bind_text(stmt, 2, nome, -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 3, static_cast<double>(custo));
    sqlite3_bind_double(stmt, 4, static_cast<double>(venda));
    sqlite3_bind_int(stmt, 5, estoque);

    bool sucesso = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return sucesso;
}

int obterIdUsuarioPorUsername(const std::string &username)
{
    if (!db || username.empty())
        return -1;

    sqlite3_stmt *stmt = nullptr;
    const char *sql = "SELECT id FROM usuarios WHERE username = ? LIMIT 1;";
    int id = -1;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_text(stmt, 1, username.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW)
            id = sqlite3_column_int(stmt, 0);

        sqlite3_finalize(stmt);
    }
    return id;
}

// Retorna uma string formatada como "09:00 - Nome do Cliente (Serviço)"
std::string buscarProximoAgendamento(int barbeiroId, const std::string &dataHoje)
{
    std::string proximoInfo = "Nenhum agendamento próximo";

    if (!db || barbeiroId <= 0)
        return proximoInfo;

    // Filtra apenas agendamentos do dia informado (ou data local atual se dataHoje vier vazio)
    // com tolerância de 10 minutos de atraso e ordenação determinística (data_hora, id)
    const char *sql =
        "SELECT a.data_hora, COALESCE(NULLIF(TRIM(a.cliente_nome), ''), 'Cliente') "
        "FROM agendamentos a "
        "INNER JOIN barbeiros b ON a.barbeiro_id = b.id AND a.usuario_id = b.usuario_id "
        "WHERE a.barbeiro_id = ? "
        "  AND substr(a.data_hora, 1, 10) = COALESCE(NULLIF(?, ''), date('now', 'localtime')) "
        "  AND a.data_hora >= datetime('now', 'localtime', '-10 minutes') "
        "ORDER BY a.data_hora ASC, a.id ASC LIMIT 1;";

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, barbeiroId);
        sqlite3_bind_text(stmt, 2, dataHoje.c_str(), -1, SQLITE_TRANSIENT);

        if (sqlite3_step(stmt) == SQLITE_ROW)
        {
            const char *dataHora = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
            const char *cliente = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));

            std::string dh = dataHora ? dataHora : "";
            std::string cli = cliente ? cliente : "Cliente";

            // Extrai apenas "HH:MM" de "YYYY-MM-DD HH:MM:SS"
            std::string horaMinuto = (dh.length() >= 16) ? dh.substr(11, 5) : dh;

            proximoInfo = horaMinuto + " - " + cli;
        }
        sqlite3_finalize(stmt);
    }

    return proximoInfo;
}

std::vector<DadosClienteCRM> obterListaClientes()
{
    std::vector<DadosClienteCRM> lista;
    if (!db)
        return lista;

    // Garante que as colunas existam no crm.db antes de consultar
    if (!colunaExiste(db, "usuarios", "data_cadastro"))
    {
        executarSQLSeguro(db, "ALTER TABLE usuarios ADD COLUMN data_cadastro TEXT DEFAULT '';", "add_data_cadastro");
        executarSQLSeguro(db, "UPDATE usuarios SET data_cadastro = strftime('%d/%m/%Y', 'now', 'localtime') WHERE data_cadastro IS NULL OR data_cadastro = '';", "fill_data_cadastro");
    }
    if (!colunaExiste(db, "usuarios", "data_vencimento"))
    {
        executarSQLSeguro(db, "ALTER TABLE usuarios ADD COLUMN data_vencimento TEXT DEFAULT '';", "add_data_vencimento");
    }
    if (!colunaExiste(db, "usuarios", "status_conta"))
    {
        executarSQLSeguro(db, "ALTER TABLE usuarios ADD COLUMN status_conta TEXT DEFAULT 'ATIVO';", "add_status_conta");
    }
    if (!colunaExiste(db, "usuarios", "motivo_bloqueio"))
    {
        executarSQLSeguro(db, "ALTER TABLE usuarios ADD COLUMN motivo_bloqueio TEXT DEFAULT '';", "add_motivo_bloqueio");
    }

    sqlite3_stmt *stmt = nullptr;
    const char *sql =
        "SELECT id, username, tipo, "
        "       COALESCE(NULLIF(TRIM(nome_exibicao), ''), username), "
        "       COALESCE(NULLIF(TRIM(tipo_negocio), ''), 'Geral'), "
        "       COALESCE(NULLIF(TRIM(nome_posto), ''), 'Cadeira'), "
        "       COALESCE(NULLIF(TRIM(nome_profissional), ''), 'Barbeiro'), "
        "       COALESCE(NULLIF(TRIM(data_cadastro), ''), '--/--/----'), "
        "       COALESCE(TRIM(data_vencimento), '') "
        "FROM usuarios "
        "WHERE tipo = 'CLIENTE' "
        "ORDER BY nome_exibicao ASC, id ASC;";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            DadosClienteCRM cliente;
            cliente.id = sqlite3_column_int(stmt, 0);

            const char *user = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
            const char *tp = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2));
            const char *nomeEx = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 3));
            const char *nicho = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 4));
            const char *posto = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 5));
            const char *prof = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 6));
            const char *dtCad = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 7));
            const char *dtVenc = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 8));

            cliente.username = user ? user : "";
            cliente.tipo = tp ? tp : "CLIENTE";
            cliente.nomeExibicao = nomeEx ? nomeEx : "Nao definido";
            cliente.tipoNegocio = nicho ? nicho : "Geral";
            cliente.nomePosto = posto ? posto : "Cadeira";
            cliente.nomeProfissional = prof ? prof : "Barbeiro";
            cliente.dataCadastro = dtCad ? dtCad : "--/--/----";
            cliente.dataVencimento = dtVenc ? dtVenc : "";

            lista.push_back(cliente);
        }
        sqlite3_finalize(stmt);
    }

    return lista;
}

std::string obterTipoNegocioPorUsername(const std::string &username)
{
    if (!db || username.empty())
        return "Geral";

    sqlite3_stmt *stmt = nullptr;
    const char *sql = "SELECT COALESCE(NULLIF(TRIM(tipo_negocio), ''), 'Geral') "
                      "FROM usuarios WHERE username = ? LIMIT 1;";
    std::string tipoNegocio = "Geral";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_text(stmt, 1, username.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW)
        {
            const char *val = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
            if (val)
                tipoNegocio = val;
        }
        sqlite3_finalize(stmt);
    }
    return tipoNegocio;
}

int verificarVencimentoConta(int usuarioId, std::string &statusAtualizado, std::string &motivoAtualizado)
{
    statusAtualizado = obterStatusContaUsuario(usuarioId, &motivoAtualizado);
    if (!db || usuarioId <= 0 || statusAtualizado != "ATIVO")
        return 9999;

    const char *sql = "SELECT COALESCE(TRIM(data_vencimento), '') FROM usuarios WHERE id = ?;";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return 9999;

    sqlite3_bind_int(stmt, 1, usuarioId);
    std::string dtStr = "";
    if (sqlite3_step(stmt) == SQLITE_ROW)
    {
        const unsigned char *txt = sqlite3_column_text(stmt, 0);
        if (txt)
            dtStr = reinterpret_cast<const char *>(txt);
    }
    sqlite3_finalize(stmt);

    int dia = 0, mes = 0, ano = 0;
    if (sscanf(dtStr.c_str(), "%d/%d/%d", &dia, &mes, &ano) != 3 || dia <= 0 || mes <= 0 || ano < 2020)
        return 9999; // Sem data configurada = acesso livre

    // Converte vencimento e data atual (meia-noite) para calcular diferenca em dias
    std::tm tmVenc = {};
    tmVenc.tm_mday = dia;
    tmVenc.tm_mon = mes - 1;
    tmVenc.tm_year = ano - 1900;
    std::time_t tVenc = std::mktime(&tmVenc);

    std::time_t agora = std::time(nullptr);
    std::tm tmHoje = *std::localtime(&agora);
    tmHoje.tm_hour = 0;
    tmHoje.tm_min = 0;
    tmHoje.tm_sec = 0;
    std::time_t tHoje = std::mktime(&tmHoje);

    int diasRestantes = static_cast<int>((tVenc - tHoje) / 86400);

    // Se passou da data de vencimento, pausa automaticamente no banco
    if (diasRestantes < 0)
    {
        statusAtualizado = "PAUSADO";
        motivoAtualizado = "Sua assinatura venceu em " + dtStr + ". Entre em contato para renovar e liberar o acesso.";
        alterarStatusContaUsuario(usuarioId, "PAUSADO", motivoAtualizado, dtStr);
    }

    return diasRestantes;
}

bool alterarStatusContaUsuario(int usuarioId, const std::string &novoStatus, const std::string &motivo, const std::string &dataVencimento)
{
    if (!db || usuarioId <= 0)
        return false;

    const char *sql = "UPDATE usuarios SET status_conta = ?, motivo_bloqueio = ?, data_vencimento = ? WHERE id = ?;";
    sqlite3_stmt *stmt = nullptr;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        return false;
    }

    sqlite3_bind_text(stmt, 1, novoStatus.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, motivo.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, dataVencimento.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, usuarioId);

    bool sucesso = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return sucesso;
}
std::string obterStatusContaUsuario(int usuarioId, std::string *motivoOut)
{
    if (motivoOut)
        *motivoOut = "";
    if (!db || usuarioId <= 0)
        return "ATIVO";

    const char *sql = "SELECT COALESCE(status_conta, 'ATIVO'), COALESCE(motivo_bloqueio, '') FROM usuarios WHERE id = ?;";
    sqlite3_stmt *stmt = nullptr;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        return "ATIVO";
    }

    sqlite3_bind_int(stmt, 1, usuarioId);

    std::string status = "ATIVO";
    if (sqlite3_step(stmt) == SQLITE_ROW)
    {
        const unsigned char *txtStatus = sqlite3_column_text(stmt, 0);
        const unsigned char *txtMotivo = sqlite3_column_text(stmt, 1);
        if (txtStatus)
            status = reinterpret_cast<const char *>(txtStatus);
        if (motivoOut && txtMotivo)
            *motivoOut = reinterpret_cast<const char *>(txtMotivo);
    }

    sqlite3_finalize(stmt);
    return status;
}

void salvarTemaUsuario(int usuarioId, int temaId)
{
    if (!db || usuarioId <= 0)
        return;

    if (temaId < 0)
        temaId = 0;

    const char *sql = "UPDATE usuarios SET tema_id = ? WHERE id = ?;";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, temaId);
        sqlite3_bind_int(stmt, 2, usuarioId);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

int obterTemaUsuario(int usuarioId)
{
    if (!db || usuarioId <= 0)
        return 0;

    int tema = 0;
    const char *sql = "SELECT COALESCE(tema_id, 0) FROM usuarios WHERE id = ? LIMIT 1;";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, usuarioId);
        if (sqlite3_step(stmt) == SQLITE_ROW)
            tema = sqlite3_column_int(stmt, 0);

        sqlite3_finalize(stmt);
    }
    return (tema >= 0) ? tema : 0;
}

// ============================================================================
// PONTES DE COMPATIBILIDADE LEGADA (REDIRECIONAM PARA AS FUNÇÕES LIMPAS)
// ============================================================================

ResultadoFinanceiroConsolidado consultarFinanceiroConsolidado(
    sqlite3 *dbConn, int usuarioId, int periodoIdx, int unidadeId, const std::string &rotuloSemUnidade)
{
    return consultarFinanceiroConsolidado(usuarioId, periodoIdx, unidadeId, rotuloSemUnidade);
}

void salvarConfiguracaoPix(sqlite3 *dbExt, int usuarioId, const std::string &chavePix, const std::string &nomeTitular, const std::string &caminhoQrCode)
{
    salvarConfiguracaoPix(usuarioId, chavePix, nomeTitular, caminhoQrCode);
}

void carregarConfiguracaoPix(sqlite3 *dbExt, int usuarioId, char *outChave, size_t sizeChave, char *outTitular, size_t sizeTitular, char *outCaminhoQr, size_t sizeCaminhoQr)
{
    carregarConfiguracaoPix(usuarioId, outChave, sizeChave, outTitular, sizeTitular, outCaminhoQr, sizeCaminhoQr);
}

void alternarStatusAtendimento(sqlite3 *dbExt, int barbeiroId)
{
    alternarStatusAtendimento(barbeiroId);
}

std::string buscarProximoAgendamento(sqlite3 *dbExt, int barbeiroId, const std::string &dataHoje)
{
    return buscarProximoAgendamento(barbeiroId, dataHoje);
}